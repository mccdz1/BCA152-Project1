#pragma once

#include "esp_err.h"
#include "monitoring.h"

void notifications_dispatch_all(const alert_event_t *ev);
esp_err_t notify_gmail(const char *subject, const char *body);
esp_err_t notify_telegram(const char *message);
esp_err_t notify_whatsapp(const char *message);
esp_err_t notify_x(const char *message);
