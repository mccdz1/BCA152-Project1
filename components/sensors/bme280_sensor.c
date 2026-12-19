#include "bme280_sensor.h"
#include "bosch/bme280.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define I2C_TIMEOUT_MS 50

static const char *TAG = "bme280";
static bool needs_configuration;

static int8_t read_registers(uint8_t reg, uint8_t *data, uint32_t length, void *device)
{
    esp_err_t err = i2c_master_transmit_receive(device, &reg, 1, data, length, I2C_TIMEOUT_MS);
    return err == ESP_OK ? BME280_OK : BME280_E_COMM_FAIL;
}

static int8_t write_registers(uint8_t reg, const uint8_t *data, uint32_t length, void *device)
{
    i2c_master_transmit_multi_buffer_info_t buffers[] = {
        { .write_buffer = &reg, .buffer_size = 1 },
        { .write_buffer = data, .buffer_size = length },
    };
    esp_err_t err = i2c_master_multi_buffer_transmit(device, buffers, 2, I2C_TIMEOUT_MS);
    return err == ESP_OK ? BME280_OK : BME280_E_COMM_FAIL;
}

static void delay_us(uint32_t period, void *device)
{
    (void)device;
    esp_rom_delay_us(period);
}

static struct bme280_dev sensor = {
    .intf = BME280_I2C_INTF,
    .read = read_registers,
    .write = write_registers,
    .delay_us = delay_us,
};

static int8_t configure_sensor(void)
{
    int8_t result = bme280_init(&sensor);
    if (result != BME280_OK) {
        return result;
    }

    const struct bme280_settings settings = {
        .osr_t = BME280_OVERSAMPLING_1X,
        .osr_h = BME280_OVERSAMPLING_1X,
        .standby_time = BME280_STANDBY_TIME_1000_MS,
    };
    result = bme280_set_sensor_settings(BME280_SEL_ALL_SETTINGS, &settings, &sensor);
    if (result != BME280_OK) {
        return result;
    }
    return bme280_set_sensor_mode(BME280_POWERMODE_NORMAL, &sensor);
}

esp_err_t bme280_sensor_init(gpio_num_t sda, gpio_num_t scl)
{
    if (sensor.intf_ptr) {
        return ESP_OK;
    }

    const i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = sda,
        .scl_io_num = scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    esp_err_t err = i2c_new_master_bus(&bus_config, &bus);
    if (err != ESP_OK) {
        return err;
    }

    esp_err_t failure = ESP_ERR_NOT_FOUND;
    const uint8_t addresses[] = { BME280_I2C_ADDR_PRIM, BME280_I2C_ADDR_SEC };
    for (size_t i = 0; i < sizeof(addresses) / sizeof(addresses[0]); ++i) {
        const uint8_t address = addresses[i];
        err = i2c_master_probe(bus, address, I2C_TIMEOUT_MS);
        if (err == ESP_ERR_NOT_FOUND) {
            continue;
        }
        if (err != ESP_OK) {
            failure = err;
            break;
        }

        const i2c_device_config_t device_config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = address,
            .scl_speed_hz = 100000,
        };
        i2c_master_dev_handle_t device;
        err = i2c_master_bus_add_device(bus, &device_config, &device);
        if (err != ESP_OK) {
            failure = err;
            break;
        }

        sensor.intf_ptr = device;
        const int8_t result = configure_sensor();
        if (result == BME280_OK) {
            // Allow the initial temperature and humidity conversion to finish.
            vTaskDelay(pdMS_TO_TICKS(10) + 1);
            ESP_LOGI(TAG, "Found at 0x%02X", address);
            return ESP_OK;
        }

        ESP_LOGW(TAG, "Initialization failed at 0x%02X (%d)", address, result);
        sensor.intf_ptr = NULL;
        i2c_master_bus_rm_device(device);
        failure = ESP_FAIL;
    }

    i2c_del_master_bus(bus);
    return failure;
}

esp_err_t bme280_sensor_read(environment_reading_t *reading)
{
    if (!reading) return ESP_ERR_INVALID_ARG;
    if (!sensor.intf_ptr) {
        return ESP_ERR_INVALID_STATE;
    }

    /* A probe that lost power also lost its sampling configuration. */
    if (needs_configuration) {
        if (configure_sensor() != BME280_OK) return ESP_FAIL;
        vTaskDelay(pdMS_TO_TICKS(10) + 1);
        needs_configuration = false;
    }
    struct bme280_data data;
    if (bme280_get_sensor_data(BME280_TEMP | BME280_HUM, &data, &sensor) != BME280_OK) {
        needs_configuration = true;
        return ESP_FAIL;
    }
    reading->temperature_c = (float)data.temperature;
    reading->humidity_pct = (float)data.humidity;
    return ESP_OK;
}
