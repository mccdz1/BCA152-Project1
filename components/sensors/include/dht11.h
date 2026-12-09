#pragma once

#include "driver/gpio.h"
#include "esp_err.h"

typedef struct {
    float temperature_c;
    float humidity_pct;
} dht11_reading_t;

esp_err_t dht11_init(gpio_num_t data_pin);
esp_err_t dht11_read(gpio_num_t data_pin, dht11_reading_t *out);
