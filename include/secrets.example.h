#pragma once

/* Copy to include/secrets.h. Keep credentials in that ignored file only. */
#define SECRET_DEVICE_ID               "Plant-01"

/* Blank SSID selects offline sensor monitoring. */
#define SECRET_WIFI_SSID               ""
#define SECRET_WIFI_PASS               ""

/* Gmail SMTP and Telegram */
#define SECRET_GMAIL_USER              ""
#define SECRET_GMAIL_APP_PASS          ""
#define SECRET_GMAIL_TO                ""
#define SECRET_TG_BOT_TOKEN            ""
#define SECRET_TG_CHAT_ID              ""

/* WhatsApp Cloud API. Use digits with the country code for the recipient. */
#define PROJECT1_ENABLE_WHATSAPP       0
#define SECRET_WA_PHONE_NUMBER_ID      ""
#define SECRET_WA_ACCESS_TOKEN         ""
#define SECRET_WA_RECIPIENT_E164       ""

/* Discord and Facebook Messenger */
#define SECRET_DISCORD_WEBHOOK_URL     ""
#define SECRET_MESSENGER_PAGE_ID       ""
#define SECRET_MESSENGER_ACCESS_TOKEN  ""
#define SECRET_MESSENGER_PSID          ""

/* Set to 1 locally to send an initial report during a demo. */
#define DEMO_SEND_STARTUP_REPORT       0
