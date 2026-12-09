idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "../include"
    REQUIRES sensors monitoring notifications nvs_flash esp_netif esp_event esp_wifi
)
