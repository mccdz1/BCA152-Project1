#include <inttypes.h>
#include <stdio.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"

#include "project_config.h"
#include "bme280_sensor.h"
#include "soil_moisture.h"
#include "monitoring.h"
#include "wifi_manager.h"
#include "notifications.h"

#define BME280_SDA_GPIO     GPIO_NUM_40
#define BME280_SCL_GPIO     GPIO_NUM_41
#define SOIL_ADC_CHANNEL    ADC_CHANNEL_0  /* GPIO1 on ESP32-S3-N16R8 */
#define SAMPLE_PERIOD_MS    5000
#define ALERT_MAX_AGE_SEC   90
#define CLOCK_VALID_FROM    1700000000LL

static const char *TAG = "main";
static QueueHandle_t s_sensor_queue;
static QueueHandle_t s_alert_queue;

static int64_t uptime_sec(void) {
    return esp_timer_get_time() / 1000000;
}

static void sensor_acquisition_task(void *arg) {
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    bool found_bme = false;
    bool adc_ready = false;
    while (1) {
        environment_reading_t environment = {0};
        soil_reading_t soil = {0};

        if (!found_bme) {
            found_bme = bme280_sensor_init(BME280_SDA_GPIO, BME280_SCL_GPIO) == ESP_OK;
        }
        if (!adc_ready) adc_ready = soil_moisture_init(SOIL_ADC_CHANNEL) == ESP_OK;
        esp_err_t air_err = found_bme ? bme280_sensor_read(&environment) : ESP_ERR_NOT_FOUND;
        esp_err_t soil_err = adc_ready ? soil_moisture_read(&soil) : ESP_ERR_INVALID_STATE;
        if (air_err != ESP_OK || soil_err != ESP_OK) {
            ESP_LOGW(TAG, "BME280 %s | ADC %s", esp_err_to_name(air_err), esp_err_to_name(soil_err));
        }

        sensor_reading_t reading = {
            .environment_valid = (air_err == ESP_OK),
            .soil_valid = (soil_err == ESP_OK),
            .temperature_c = environment.temperature_c,
            .humidity_pct = environment.humidity_pct,
            .soil_raw = soil.raw_adc,
            .soil_mv = soil.voltage_mv,
            .sampled_at_sec = uptime_sec(),
            .timestamp_unix = (int64_t)time(NULL),
        };
        if (xQueueSend(s_sensor_queue, &reading, 0) != pdTRUE) {
            ESP_LOGW(TAG, "Sensor queue full, dropping sample");
        }
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(SAMPLE_PERIOD_MS));
    }
}

static void log_reading(const sensor_reading_t *r) {
    char air[64] = "unavailable", soil[64] = "unavailable", when[36];
    float pct = -1.0f;
    if (r->environment_valid) {
        snprintf(air, sizeof(air), "%.1f C | Humidity: %.1f%%", r->temperature_c, r->humidity_pct);
    }
    if (r->soil_valid) {
        pct = monitoring_mv_to_moisture_pct(r->soil_mv, SOIL_DRY_MV, SOIL_WET_MV);
        snprintf(soil, sizeof(soil), "%.1f%% (%d mV, raw=%d)", pct, r->soil_mv, r->soil_raw);
    }
    if (r->timestamp_unix >= CLOCK_VALID_FROM) {
        time_t t = (time_t)r->timestamp_unix;
        struct tm utc;
        gmtime_r(&t, &utc);
        strftime(when, sizeof(when), "%Y-%m-%dT%H:%M:%SZ", &utc);
    } else {
        snprintf(when, sizeof(when), "uptime %" PRId64 " s", r->sampled_at_sec);
    }
    ESP_LOGI(TAG, "Plant readings | %s | Air: %s | Soil: %s | %s", when, air, soil,
             monitoring_state_str(monitoring_classify(r, pct)));
}

static void monitoring_task(void *arg) {
    (void)arg;
    monitor_ctx_t ctx;
    monitoring_init(&ctx);
    sensor_reading_t r;
    while (xQueueReceive(s_sensor_queue, &r, portMAX_DELAY) == pdTRUE) {
        int64_t now = uptime_sec();
        monitoring_validate(&r, now);
        log_reading(&r);
        alert_event_t ev;
        if (!monitoring_process_reading(&ctx, &r, now, DEMO_SEND_STARTUP_REPORT, &ev)) continue;
        ESP_LOGI(TAG, "Confirmed %s | %s", monitoring_state_str(ev.state), ev.reason);
        if (s_alert_queue && xQueueSend(s_alert_queue, &ev, 0) != pdTRUE) {
            ESP_LOGW(TAG, "Alert queue full, notification dropped");
        }
    }
}

static void notification_task(void *arg) {
    (void)arg;
    alert_event_t ev;
    while (xQueueReceive(s_alert_queue, &ev, portMAX_DELAY) == pdTRUE) {
        int64_t age = uptime_sec() - ev.sampled_at_sec;
        if (age >= 0 && age < ALERT_MAX_AGE_SEC) {
            const TickType_t wait = pdMS_TO_TICKS((ALERT_MAX_AGE_SEC - age) * 1000);
            if (wifi_manager_wait_ready(wait)) {
                age = uptime_sec() - ev.sampled_at_sec;
                if (age >= 0 && age <= ALERT_MAX_AGE_SEC && time(NULL) >= CLOCK_VALID_FROM) {
                    /* A sample acquired before SNTP still belongs to the acquisition time. */
                    if (ev.timestamp_unix < CLOCK_VALID_FROM) {
                        ev.timestamp_unix = (int64_t)time(NULL) - age;
                    }
                    notifications_dispatch_all(&ev);
                    continue;
                }
            }
        }
        ESP_LOGW(TAG, "Dropped %s alert (expired or network/clock unavailable)",
                 monitoring_state_str(ev.state));
    }
}

void app_main(void) {
    ESP_LOGI(TAG, "Booting Smart Plant Monitoring System (%s)", SECRET_DEVICE_ID);
    s_sensor_queue = xQueueCreate(8, sizeof(sensor_reading_t));
    ESP_ERROR_CHECK(s_sensor_queue ? ESP_OK : ESP_ERR_NO_MEM);
    if (SECRET_WIFI_SSID[0]) s_alert_queue = xQueueCreate(4, sizeof(alert_event_t));

    /* Start sensing first. Only the notification task waits for a network and UTC. */
    ESP_ERROR_CHECK(xTaskCreate(monitoring_task, "mon_task", 4096, NULL, 4, NULL)
                    == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreate(sensor_acquisition_task, "sensor_task", 4096, NULL, 5, NULL)
                    == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    if (!SECRET_WIFI_SSID[0]) {
        ESP_LOGI(TAG, "Sensor-only mode, Wi-Fi SSID is empty");
        return;
    }
    esp_err_t err = s_alert_queue ? nvs_flash_init() : ESP_ERR_NO_MEM;
    if (err == ESP_OK) err = wifi_manager_start(SECRET_WIFI_SSID, SECRET_WIFI_PASS);
    if (err == ESP_OK && xTaskCreate(notification_task, "notify_task", 12288, NULL, 3, NULL) != pdPASS) {
        err = ESP_ERR_NO_MEM;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Alerts unavailable (%s), sensing continues", esp_err_to_name(err));
    }
}
