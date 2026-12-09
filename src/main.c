#include <stdio.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "secrets.h"
#include "dht11.h"
#include "soil_moisture.h"
#include "monitoring.h"
#include "wifi_manager.h"
#include "notifications.h"

#define DHT11_GPIO          GPIO_NUM_5
#define SOIL_ADC_CHANNEL    ADC_CHANNEL_3  /* GPIO4 on ESP32-S3-N16R8 */
#define SAMPLE_PERIOD_MS    5000

static const char *TAG = "main";
static QueueHandle_t s_sensor_queue = NULL;
static QueueHandle_t s_alert_queue  = NULL;

static void sensor_acquisition_task(void *arg) {
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(SAMPLE_PERIOD_MS);

    while (1) {
        dht11_reading_t dht = {0};
        soil_reading_t soil = {0};

        esp_err_t dht_err  = dht11_read(DHT11_GPIO, &dht);
        esp_err_t soil_err = soil_moisture_read(&soil);

        sensor_reading_t reading = {
            .dht_valid = (dht_err == ESP_OK),
            .soil_valid = (soil_err == ESP_OK),
            .temperature_c = dht.temperature_c,
            .humidity_pct = dht.humidity_pct,
            .soil_raw = soil.raw_adc,
            .soil_mv = soil.voltage_mv,
            .timestamp_unix = (int64_t)time(NULL),
        };

        if (xQueueSend(s_sensor_queue, &reading, pdMS_TO_TICKS(100)) != pdTRUE) {
            ESP_LOGW(TAG, "Sensor queue full; dropping sample");
        }

        vTaskDelayUntil(&last_wake, period);
    }
}

static void monitoring_task(void *arg) {
    (void)arg;
    monitor_ctx_t ctx;
    monitoring_init(&ctx);

    sensor_reading_t r;
    while (xQueueReceive(s_sensor_queue, &r, portMAX_DELAY) == pdTRUE) {
        float pct = r.soil_valid
            ? monitoring_mv_to_moisture_pct(r.soil_mv, SOIL_DRY_MV, SOIL_WET_MV)
            : -1.0f;
        plant_state_t instant = monitoring_classify(&r, pct);

        ESP_LOGI(TAG, "Sample: T=%.1fC RH=%.1f%% Soil=%.1f%% (%d mV, raw=%d) -> %s",
                 r.temperature_c, r.humidity_pct, pct, r.soil_mv, r.soil_raw,
                 monitoring_state_str(instant));

        alert_event_t ev;
        if (monitoring_process_reading(&ctx, &r, r.timestamp_unix,
                                       DEMO_SEND_STARTUP_REPORT, &ev)) {
            if (xQueueSend(s_alert_queue, &ev, pdMS_TO_TICKS(200)) != pdTRUE) {
                ESP_LOGW(TAG, "Alert queue full; notification dropped");
            }
        }
    }
}

static void notification_task(void *arg) {
    (void)arg;
    alert_event_t ev;
    while (xQueueReceive(s_alert_queue, &ev, portMAX_DELAY) == pdTRUE) {
        if (!wifi_manager_wait_connected(pdMS_TO_TICKS(15000))) {
            ESP_LOGW(TAG, "Offline: cannot dispatch %s alert right now",
                     monitoring_state_str(ev.state));
            continue;
        }
        if (time(NULL) < 1700000000) {
            wifi_manager_sync_time();
            ev.timestamp_unix = (int64_t)time(NULL);
        }
        notifications_dispatch_all(&ev);
    }
}

void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    ESP_LOGI(TAG, "Booting Smart Plant Monitoring System (%s)", SECRET_DEVICE_ID);
    ESP_ERROR_CHECK(dht11_init(DHT11_GPIO));
    ESP_ERROR_CHECK(soil_moisture_init(SOIL_ADC_CHANNEL));
    ESP_ERROR_CHECK(wifi_manager_start(SECRET_WIFI_SSID, SECRET_WIFI_PASS));

    if (wifi_manager_wait_connected(pdMS_TO_TICKS(15000))) {
        wifi_manager_sync_time();
    }

    s_sensor_queue = xQueueCreate(8, sizeof(sensor_reading_t));
    s_alert_queue  = xQueueCreate(4, sizeof(alert_event_t));

    /* Priorities: Sensor (5) > Monitoring (4) > Network Notification (3) */
    xTaskCreate(sensor_acquisition_task, "sensor_task", 4096, NULL, 5, NULL);
    xTaskCreate(monitoring_task,         "mon_task",    4096, NULL, 4, NULL);
    xTaskCreate(notification_task,       "notify_task", 10240, NULL, 3, NULL);
}
