#pragma once

#include "driver/gpio.h"
#include "esp_err.h"

typedef struct {
    float temperature_c;
    float humidity_pct;
} environment_reading_t;

esp_err_t bme280_sensor_init(gpio_num_t sda, gpio_num_t scl);
esp_err_t bme280_sensor_read(environment_reading_t *reading);
