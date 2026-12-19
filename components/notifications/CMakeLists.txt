idf_component_register(
    SRCS "wifi_manager.c" "encoding.c" "notifications.c"
    INCLUDE_DIRS "include" "../../include"
    REQUIRES esp_wifi esp_netif esp_event esp_http_client esp-tls mbedtls monitoring freertos log esp_timer
)
