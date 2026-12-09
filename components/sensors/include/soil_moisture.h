#pragma once

#include "esp_err.h"
#include "esp_adc/adc_oneshot.h"

typedef struct {
    int raw_adc;
    int voltage_mv;
} soil_reading_t;

esp_err_t soil_moisture_init(adc_channel_t channel);
esp_err_t soil_moisture_read(soil_reading_t *out);
