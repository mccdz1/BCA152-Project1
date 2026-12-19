#include "wifi_manager.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include <string.h>

#define RECONNECT_US (5 * 1000000ULL)

static const char *TAG = "wifi_mgr";
static EventGroupHandle_t s_wifi_events;
static esp_timer_handle_t s_retry;

static void schedule_reconnect(void) {
    esp_err_t err = esp_timer_start_once(s_retry, RECONNECT_US);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "Reconnect timer failed (%s)", esp_err_to_name(err));
    }
}

static void connect_station(void *arg) {
    (void)arg;
    if (wifi_manager_is_connected()) return;
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Connect failed (%s), retry in 5 s", esp_err_to_name(err));
        schedule_reconnect();
    }
}

static void time_updated(struct timeval *tv) {
    (void)tv;
    xEventGroupSetBits(s_wifi_events, TIME_SYNCED_BIT);
    ESP_LOGI(TAG, "SNTP time synchronized");
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        connect_station(NULL);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_wifi_events, WIFI_CONNECTED_BIT);
        const wifi_event_sta_disconnected_t *event = data;
        ESP_LOGW(TAG, "Wi-Fi disconnected (reason %d), retry in 5 s", event->reason);
        schedule_reconnect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ESP_LOGI(TAG, "Wi-Fi connected, IP assigned");
        xEventGroupSetBits(s_wifi_events, WIFI_CONNECTED_BIT);
        if (esp_netif_sntp_start() != ESP_OK) ESP_LOGW(TAG, "SNTP start failed");
    }
}

esp_err_t wifi_manager_start(const char *ssid, const char *pass) {
    wifi_config_t station = {0};
    if (!ssid || !*ssid || !pass || strlen(ssid) > sizeof(station.sta.ssid) ||
        strlen(pass) > sizeof(station.sta.password)) return ESP_ERR_INVALID_ARG;
    memcpy(station.sta.ssid, ssid, strlen(ssid));
    memcpy(station.sta.password, pass, strlen(pass));
    station.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    s_wifi_events = xEventGroupCreate();
    if (!s_wifi_events) return ESP_ERR_NO_MEM;
    const esp_timer_create_args_t timer = { .callback = connect_station, .name = "wifi_retry" };
    ESP_RETURN_ON_ERROR(esp_timer_create(&timer, &s_retry), TAG, "Retry timer");
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "Network initialization");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "Event loop");
    if (!esp_netif_create_default_wifi_sta()) return ESP_ERR_NO_MEM;

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "Wi-Fi initialization");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "Wi-Fi storage");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL), TAG, "Wi-Fi events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL), TAG, "IP events");

    esp_sntp_config_t clock = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    clock.start = false;
    clock.wait_for_sync = false;
    clock.sync_cb = time_updated;
    ESP_RETURN_ON_ERROR(esp_netif_sntp_init(&clock), TAG, "SNTP initialization");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "Station mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &station), TAG, "Station settings");
    return esp_wifi_start();
}

bool wifi_manager_wait_ready(TickType_t timeout_ticks) {
    if (!s_wifi_events) return false;
    const EventBits_t ready = WIFI_CONNECTED_BIT | TIME_SYNCED_BIT;
    EventBits_t bits = xEventGroupWaitBits(s_wifi_events, ready, pdFALSE, pdTRUE, timeout_ticks);
    return (bits & ready) == ready;
}

bool wifi_manager_is_connected(void) {
    if (!s_wifi_events) return false;
    return (xEventGroupGetBits(s_wifi_events) & WIFI_CONNECTED_BIT) != 0;
}
