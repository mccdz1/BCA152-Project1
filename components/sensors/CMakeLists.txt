idf_component_register(
    SRCS "dht11.c" "soil_moisture.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio esp_adc esp_timer esp_rom freertos log
)
