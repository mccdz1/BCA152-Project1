#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#define WIFI_CONNECTED_BIT BIT0
#define TIME_SYNCED_BIT    BIT1

esp_err_t wifi_manager_start(const char *ssid, const char *pass);
bool wifi_manager_wait_connected(TickType_t timeout_ticks);
bool wifi_manager_is_connected(void);
void wifi_manager_sync_time(void);
