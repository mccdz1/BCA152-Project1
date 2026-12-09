idf_component_register(
    SRCS "bme280_sensor.c" "bosch/bme280.c" "soil_moisture.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio esp_adc
    PRIV_REQUIRES esp_driver_i2c esp_rom freertos log
)
