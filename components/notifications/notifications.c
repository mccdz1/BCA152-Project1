#include "notifications.h"
#include "encoding.h"
#include "secrets.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_tls.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "notify";
#define MAX_RETRIES 3

static esp_err_t https_post_json(const char *service,
                                 const char *url,
                                 const char *auth_header,
                                 const char *json_body) {
    for (int attempt = 1; attempt <= MAX_RETRIES; attempt++) {
        esp_http_client_config_t cfg = {
            .url = url,
            .method = HTTP_METHOD_POST,
            .timeout_ms = 12000,
            .crt_bundle_attach = esp_crt_bundle_attach,
        };
        esp_http_client_handle_t client = esp_http_client_init(&cfg);
        if (!client) return ESP_FAIL;

        esp_http_client_set_header(client, "Content-Type", "application/json");
        if (auth_header && auth_header[0]) {
            esp_http_client_set_header(client, "Authorization", auth_header);
        }
        esp_http_client_set_post_field(client, json_body, (int)strlen(json_body));

        esp_err_t err = esp_http_client_perform(client);
        int status = (err == ESP_OK) ? esp_http_client_get_status_code(client) : -1;
        esp_http_client_cleanup(client);

        if (err == ESP_OK && status >= 200 && status < 300) {
            ESP_LOGI(TAG, "%s POST -> HTTP %d", service, status);
            return ESP_OK;
        }
        ESP_LOGW(TAG, "%s POST failed (attempt %d/%d): err=%s http=%d",
                 service, attempt, MAX_RETRIES, esp_err_to_name(err), status);
        if (status == 400 || status == 401 || status == 403) break;
        vTaskDelay(pdMS_TO_TICKS(1500 * attempt));
    }
    return ESP_FAIL;
}

static esp_err_t smtp_cmd(esp_tls_t *tls, const char *cmd, const char *expect_code) {
    size_t left = cmd ? strlen(cmd) : 0;
    while (left) {
        int n = esp_tls_conn_write(tls, cmd, left);
        if (n <= 0) return ESP_FAIL;
        cmd += n;
        left -= n;
    }

    // EHLO may span multiple TLS reads. A hyphen after the code means more lines.
    char prefix[4];
    size_t pos = 0;
    for (size_t total = 0; total < 16384; ++total) {
        char ch;
        if (esp_tls_conn_read(tls, &ch, 1) != 1) return ESP_FAIL;
        if (ch == '\r') continue;
        if (ch != '\n') {
            if (pos < sizeof(prefix)) prefix[pos] = ch;
            ++pos;
            continue;
        }
        if (pos < 3) return ESP_FAIL;
        if (memcmp(prefix, expect_code, 3) != 0) {
            ESP_LOGE(TAG, "SMTP expected %s, received %.3s", expect_code, prefix);
            return ESP_FAIL;
        }
        if (pos == 3 || prefix[3] == ' ') return ESP_OK;
        if (prefix[3] != '-') return ESP_FAIL;
        pos = 0;
    }
    return ESP_FAIL;
}

esp_err_t notify_gmail(const char *subject, const char *body) {
    esp_tls_cfg_t cfg = {
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
    };
    // Retry only the handshake, before any mail can be submitted.
    esp_tls_t *tls = NULL;
    for (int attempt = 1; attempt <= 2; ++attempt) {
        tls = esp_tls_init();
        if (!tls) return ESP_ERR_NO_MEM;
        if (esp_tls_conn_new_sync("smtp.gmail.com", strlen("smtp.gmail.com"), 465, &cfg, tls) > 0)
            break;
        esp_tls_conn_destroy(tls);
        ESP_LOGW(TAG, "Gmail TLS connection failed (attempt %d/2)", attempt);
        if (attempt == 2) return ESP_FAIL;
        vTaskDelay(pdMS_TO_TICKS(1500));
    }

    char cmd[1024];
    char b64_user[128], b64_pass[128];
    enc_base64((const uint8_t *)SECRET_GMAIL_USER, strlen(SECRET_GMAIL_USER), b64_user, sizeof(b64_user));
    enc_base64((const uint8_t *)SECRET_GMAIL_APP_PASS, strlen(SECRET_GMAIL_APP_PASS), b64_pass, sizeof(b64_pass));

    esp_err_t res = ESP_FAIL;
    if (smtp_cmd(tls, NULL, "220") != ESP_OK) goto cleanup;
    if (smtp_cmd(tls, "EHLO esp32s3.local\r\n", "250") != ESP_OK) goto cleanup;
    if (smtp_cmd(tls, "AUTH LOGIN\r\n", "334") != ESP_OK) goto cleanup;

    snprintf(cmd, sizeof(cmd), "%s\r\n", b64_user);
    if (smtp_cmd(tls, cmd, "334") != ESP_OK) goto cleanup;

    snprintf(cmd, sizeof(cmd), "%s\r\n", b64_pass);
    if (smtp_cmd(tls, cmd, "235") != ESP_OK) goto cleanup;

    snprintf(cmd, sizeof(cmd), "MAIL FROM:<%s>\r\n", SECRET_GMAIL_USER);
    if (smtp_cmd(tls, cmd, "250") != ESP_OK) goto cleanup;

    snprintf(cmd, sizeof(cmd), "RCPT TO:<%s>\r\n", SECRET_GMAIL_TO);
    if (smtp_cmd(tls, cmd, "250") != ESP_OK) goto cleanup;

    if (smtp_cmd(tls, "DATA\r\n", "354") != ESP_OK) goto cleanup;

    snprintf(cmd, sizeof(cmd),
             "From: %s\r\nTo: %s\r\nSubject: %s\r\nContent-Type: text/plain; charset=UTF-8\r\n\r\n%s\r\n.\r\n",
             SECRET_GMAIL_USER, SECRET_GMAIL_TO, subject, body);
    if (smtp_cmd(tls, cmd, "250") != ESP_OK) goto cleanup;

    smtp_cmd(tls, "QUIT\r\n", "221");
    ESP_LOGI(TAG, "Gmail accepted the notification");
    res = ESP_OK;

cleanup:
    esp_tls_conn_destroy(tls);
    return res;
}

esp_err_t notify_telegram(const char *message) {
    char url[192], esc_msg[768], payload[900];
    snprintf(url, sizeof(url), "https://api.telegram.org/bot%s/sendMessage", SECRET_TG_BOT_TOKEN);
    enc_json_escape(message, esc_msg, sizeof(esc_msg));
    snprintf(payload, sizeof(payload), "{\"chat_id\":\"%s\",\"text\":\"%s\"}",
             SECRET_TG_CHAT_ID, esc_msg);
    return https_post_json("Telegram", url, NULL, payload);
}

esp_err_t notify_whatsapp(const char *message) {
    char url[192], auth[320], esc_msg[768], payload[1024];
    snprintf(url, sizeof(url), "https://graph.facebook.com/v25.0/%s/messages",
             SECRET_WA_PHONE_NUMBER_ID);
    snprintf(auth, sizeof(auth), "Bearer %s", SECRET_WA_ACCESS_TOKEN);
    enc_json_escape(message, esc_msg, sizeof(esc_msg));
    snprintf(payload, sizeof(payload),
             "{\"messaging_product\":\"whatsapp\",\"to\":\"%s\",\"type\":\"text\","
             "\"text\":{\"body\":\"%s\"}}",
             SECRET_WA_RECIPIENT_E164, esc_msg);
    return https_post_json("WhatsApp", url, auth, payload);
}

#ifndef SECRET_DISCORD_WEBHOOK_URL
#define SECRET_DISCORD_WEBHOOK_URL ""
#endif

static esp_err_t notify_discord(const char *message) {
    const char prefix[] = "https://discord.com/api/webhooks/";
    const char *url = SECRET_DISCORD_WEBHOOK_URL;
    if (strncmp(url, prefix, sizeof(prefix) - 1) != 0 || strpbrk(url, " \t\r\n?#")) {
        ESP_LOGE(TAG, "Use the original Discord webhook URL");
        return ESP_ERR_INVALID_ARG;
    }
    char escaped[1024], payload[1100];
    enc_json_escape(message, escaped, sizeof(escaped));
    snprintf(payload, sizeof(payload),
             "{\"content\":\"%s\",\"allowed_mentions\":{\"parse\":[]}}", escaped);
    return https_post_json("Discord", SECRET_DISCORD_WEBHOOK_URL "?wait=true", NULL, payload);
}

#if defined(SECRET_MESSENGER_PAGE_ID) && defined(SECRET_MESSENGER_ACCESS_TOKEN) && defined(SECRET_MESSENGER_PSID)
static const char *dispatch_messenger(const char *message) {
    const char *recipient = SECRET_MESSENGER_PSID;
    if (!recipient[0] || !SECRET_MESSENGER_ACCESS_TOKEN[0] || !SECRET_MESSENGER_PAGE_ID[0])
        return "OFF";
    if (strspn(recipient, "0123456789") != strlen(recipient) ||
        strcmp(recipient, SECRET_MESSENGER_PAGE_ID) == 0)
        return "INVALID ID";

    char escaped[1024], payload[1200];
    enc_json_escape(message, escaped, sizeof(escaped));
    int n = snprintf(payload, sizeof(payload),
        "{\"recipient\":{\"id\":\"%s\"},\"messaging_type\":\"UPDATE\","
        "\"message\":{\"text\":\"%s\"}}", recipient, escaped);
    if (n < 0 || (size_t)n >= sizeof(payload)) return "FAIL";
    return https_post_json("Messenger",
        "https://graph.facebook.com/v25.0/" SECRET_MESSENGER_PAGE_ID "/messages",
        "Bearer " SECRET_MESSENGER_ACCESS_TOKEN, payload) == ESP_OK ? "OK" : "FAIL";
}
#else
static const char *dispatch_messenger(const char *message) {
    (void)message;
    return "OFF";
}
#endif

void notifications_dispatch_all(const alert_event_t *ev) {
    char msg[512];
    char subject[96];
    monitoring_format_message(SECRET_DEVICE_ID, ev, msg, sizeof(msg));
    snprintf(subject, sizeof(subject), "[%s] Plant Alert: %s",
             SECRET_DEVICE_ID, monitoring_state_str(ev->state));

#ifdef PROJECT1_GMAIL_TEST
    // Send one alert per boot during the isolated Gmail test.
    static bool attempted = false;
    if (attempted) return;
    attempted = true;
    ESP_LOGI(TAG, "Gmail test: %s", ev->reason);
    esp_err_t result = notify_gmail(subject, msg);
    ESP_LOGI(TAG, "Gmail test result: %s", result == ESP_OK ? "OK" : "FAIL");
#else
    ESP_LOGI(TAG, "Dispatching notification: %s", ev->reason);
    esp_err_t r_mail = notify_gmail(subject, msg);
    esp_err_t r_tg   = notify_telegram(msg);
    const char *whatsapp = "OFF";
#if defined(PROJECT1_ENABLE_WHATSAPP) && PROJECT1_ENABLE_WHATSAPP
    whatsapp = notify_whatsapp(msg) == ESP_OK ? "OK" : "FAIL";
#endif

    const char *discord = "OFF";
    if (SECRET_DISCORD_WEBHOOK_URL[0]) {
        discord = notify_discord(msg) == ESP_OK ? "OK" : "FAIL";
    }
    const char *messenger = dispatch_messenger(msg);
    ESP_LOGI(TAG, "Delivery summary -> Gmail:%s Telegram:%s WhatsApp:%s Discord:%s Messenger:%s",
             r_mail == ESP_OK ? "OK" : "FAIL",
             r_tg   == ESP_OK ? "OK" : "FAIL",
             whatsapp, discord, messenger);
#endif
}
