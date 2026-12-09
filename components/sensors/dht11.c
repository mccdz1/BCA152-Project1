#include "dht11.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "dht11";
static portMUX_TYPE s_dht_mux = portMUX_INITIALIZER_UNLOCKED;

static int wait_for_level(gpio_num_t pin, int level, int timeout_us) {
    int64_t start = esp_timer_get_time();
    while (gpio_get_level(pin) != level) {
        if ((esp_timer_get_time() - start) > timeout_us) {
            return -1;
        }
    }
    return (int)(esp_timer_get_time() - start);
}

esp_err_t dht11_init(gpio_num_t data_pin) {
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << data_pin),
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    esp_err_t err = gpio_config(&io_conf);
    if (err == ESP_OK) {
        gpio_set_level(data_pin, 1);
    }
    return err;
}

esp_err_t dht11_read(gpio_num_t data_pin, dht11_reading_t *out) {
    if (!out) return ESP_ERR_INVALID_ARG;

    uint8_t data[5] = {0};

    /* DHT11 start signal: >=18 ms LOW (use 20 ms via FreeRTOS delay), then 20-40 us HIGH */
    gpio_set_direction(data_pin, GPIO_MODE_OUTPUT_OD);
    gpio_set_level(data_pin, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(data_pin, 1);
    esp_rom_delay_us(30);
    gpio_set_direction(data_pin, GPIO_MODE_INPUT);

    /* Timing-critical 40-bit read */
    portENTER_CRITICAL(&s_dht_mux);

    if (wait_for_level(data_pin, 0, 100) < 0 ||
        wait_for_level(data_pin, 1, 120) < 0 ||
        wait_for_level(data_pin, 0, 120) < 0) {
        portEXIT_CRITICAL(&s_dht_mux);
        ESP_LOGW(TAG, "DHT11 response timeout");
        return ESP_ERR_TIMEOUT;
    }

    for (int i = 0; i < 40; i++) {
        if (wait_for_level(data_pin, 1, 80) < 0) {
            portEXIT_CRITICAL(&s_dht_mux);
            return ESP_ERR_TIMEOUT;
        }
        int high_us = wait_for_level(data_pin, 0, 100);
        if (high_us < 0) {
            portEXIT_CRITICAL(&s_dht_mux);
            return ESP_ERR_TIMEOUT;
        }
        data[i / 8] <<= 1;
        /* '0' is ~26-28 us high; '1' is ~70 us high */
        if (high_us > 40) {
            data[i / 8] |= 1;
        }
    }

    portEXIT_CRITICAL(&s_dht_mux);

    uint8_t checksum = (uint8_t)(data[0] + data[1] + data[2] + data[3]);
    if (checksum != data[4]) {
        ESP_LOGW(TAG, "Checksum mismatch: calc=0x%02X got=0x%02X", checksum, data[4]);
        return ESP_ERR_INVALID_CRC;
    }

    /* DHT11 format: integer byte + tenths byte */
    float rh = (float)data[0] + ((float)(data[1] % 10) * 0.1f);
    float tc = (float)data[2] + ((float)(data[3] % 10) * 0.1f);

    /* Reject implausible out-of-spec DHT11 readings (0-50 C, 10-95 %RH) */
    if (rh < 10.0f || rh > 95.0f || tc < 0.0f || tc > 50.0f) {
        ESP_LOGW(TAG, "Implausible DHT11 values: T=%.1f RH=%.1f", tc, rh);
        return ESP_ERR_INVALID_RESPONSE;
    }

    out->temperature_c = tc;
    out->humidity_pct = rh;
    return ESP_OK;
}
