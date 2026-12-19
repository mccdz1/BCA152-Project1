#include "soil_moisture.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"

static const char *TAG = "soil_adc";
static adc_oneshot_unit_handle_t s_adc_handle = NULL;
static adc_cali_handle_t s_cali_handle = NULL;
static adc_channel_t s_channel;

esp_err_t soil_moisture_init(adc_channel_t channel) {
    s_channel = channel;

    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = ADC_UNIT_1,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    esp_err_t err = adc_oneshot_new_unit(&unit_cfg, &s_adc_handle);
    if (err != ESP_OK) return err;

    adc_oneshot_chan_cfg_t chan_cfg = {
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .atten = ADC_ATTEN_DB_12,
    };
    err = adc_oneshot_config_channel(s_adc_handle, s_channel, &chan_cfg);
    if (err != ESP_OK) {
        adc_oneshot_del_unit(s_adc_handle);
        s_adc_handle = NULL;
        return err;
    }

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = ADC_UNIT_1,
        .chan = s_channel,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali_handle) != ESP_OK) {
        ESP_LOGW(TAG, "Curve fitting calibration unavailable; falling back to linear estimate");
        s_cali_handle = NULL;
    }
#endif
    return ESP_OK;
}

esp_err_t soil_moisture_read(soil_reading_t *out) {
    if (!out || !s_adc_handle) return ESP_ERR_INVALID_STATE;

    const int samples = 8;
    int sum_raw = 0;
    for (int i = 0; i < samples; i++) {
        int val = 0;
        esp_err_t err = adc_oneshot_read(s_adc_handle, s_channel, &val);
        if (err != ESP_OK) return err;
        sum_raw += val;
    }

    int avg_raw = sum_raw / samples;
    int mv = 0;
    if (s_cali_handle) {
        esp_err_t err = adc_cali_raw_to_voltage(s_cali_handle, avg_raw, &mv);
        if (err != ESP_OK) return err;
    } else {
        mv = (avg_raw * 3100) / 4095;
    }

    /* A floating input can look plausible. Reject definite rails and bad voltages. */
    if (avg_raw <= 0 || avg_raw >= 4095 || mv < 200 || mv > 3250) {
        ESP_LOGW(TAG, "Soil sensor voltage out of plausible range: %d mV (raw=%d)", mv, avg_raw);
        return ESP_ERR_INVALID_RESPONSE;
    }

    out->raw_adc = avg_raw;
    out->voltage_mv = mv;
    return ESP_OK;
}
