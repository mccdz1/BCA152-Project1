#pragma once

#define SECRET_DEVICE_ID          "Plant-01-ESP32S3"

/* Wi-Fi */
#define SECRET_WIFI_SSID          "YOUR_WIFI_SSID"
#define SECRET_WIFI_PASS          "YOUR_WIFI_PASSWORD"

/* Gmail SMTPS (port 465) */
#define SECRET_GMAIL_USER         "your_test_sender@gmail.com"
#define SECRET_GMAIL_APP_PASS     "xxxxxxxxxxxxxxxx"
#define SECRET_GMAIL_TO           "recipient@gmail.com"

/* Telegram Bot API */
#define SECRET_TG_BOT_TOKEN       "123456789:REPLACE_WITH_BOT_TOKEN"
#define SECRET_TG_CHAT_ID         "123456789"

/* Meta WhatsApp Cloud API */
#define SECRET_WA_PHONE_NUMBER_ID "123456789012345"
#define SECRET_WA_ACCESS_TOKEN    "REPLACE_WITH_META_TOKEN"
#define SECRET_WA_RECIPIENT_E164  "639171234567" /* country code + number, no + */

/* X API v2 (OAuth 1.0a) */
#define SECRET_X_CONSUMER_KEY     "REPLACE_WITH_CONSUMER_KEY"
#define SECRET_X_CONSUMER_SECRET  "REPLACE_WITH_CONSUMER_SECRET"
#define SECRET_X_ACCESS_TOKEN     "REPLACE_WITH_ACCESS_TOKEN"
#define SECRET_X_TOKEN_SECRET     "REPLACE_WITH_TOKEN_SECRET"

/* Set to 1 ONLY during live demo if you want a boot test trigger to bypass cooldown */
#define DEMO_SEND_STARTUP_REPORT  1
