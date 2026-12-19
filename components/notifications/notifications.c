#include "notifications.h"
#include "encoding.h"
#include "project_config.h"
#include "http_response.h"
#include "esp_timer.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_tls.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdarg.h>
#include <strings.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "notify";

// Only the notification worker sends requests. Keep the response buffer out of
// its stack so TLS and the payload can both fit on the board.
typedef struct {
    char body[2048];
    size_t len;
    bool overflow;
    unsigned retry_after;
} api_response_t;

static bool format(char *dest, size_t cap, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
static bool format(char *dest, size_t cap, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(dest, cap, fmt, args);
    va_end(args);
    return n >= 0 && (size_t)n < cap;
}

static bool digits(const char *s) {
    return s[0] && s[strspn(s, "0123456789")] == '\0';
}

static bool valid_token(const char *s) {
    // Reject whitespace, controls and separators in URL path components.
    return s[0] && s[strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.")] == '\0';
}

static bool valid_bearer(const char *s) {
    if (!*s) return false;
    for (; *s; ++s) {
        if ((unsigned char)*s <= 32 || (unsigned char)*s >= 127) return false;
    }
    return true;
}

static esp_err_t capture_response(esp_http_client_event_t *evt) {
    api_response_t *r = evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_HEADER && evt->header_key &&
        strcasecmp(evt->header_key, "Retry-After") == 0) {
        r->retry_after = backoff_seconds(evt->header_value);
    } else if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0) {
        size_t n = (size_t)evt->data_len;
        if (n >= sizeof(r->body) - r->len || memchr(evt->data, '\0', n)) {
            r->overflow = true;
        } else {
            memcpy(r->body + r->len, evt->data, n);
            r->len += n;
            r->body[r->len] = '\0';
        }
    }
    return ESP_OK;
}

static esp_err_t https_post_json(service_t service, const char *url,
                                 const char *auth_header, const char *json_body) {
    static const char *const names[] = {"Telegram", "WhatsApp", "Discord", "Messenger"};
    static int64_t blocked_until_us[SERVICE_COUNT];
    static api_response_t response;
    const char *name = names[service];
    if (esp_timer_get_time() < blocked_until_us[service]) {
        ESP_LOGW(TAG, "%s skipped during rate limit", name);
        return ESP_FAIL;
    }
    // The SDK may log entire URLs on parse errors and headers at debug level.
    esp_log_level_set("HTTP_CLIENT", ESP_LOG_NONE);
    esp_log_level_set("HTTP_AUTH", ESP_LOG_NONE);
    if (strncmp(url, "https://", 8) != 0) return ESP_ERR_INVALID_ARG;

    for (int attempt = 1; attempt <= 2; ++attempt) {
        memset(&response, 0, sizeof(response));
        esp_http_client_config_t cfg = {
            .url = url,
            .method = HTTP_METHOD_POST,
            .timeout_ms = 12000,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .transport_type = HTTP_TRANSPORT_OVER_SSL,
            .disable_auto_redirect = true,
            .max_authorization_retries = -1,
            .event_handler = capture_response,
            .user_data = &response,
            .buffer_size_tx = 1024,
        };
        esp_http_client_handle_t client = esp_http_client_init(&cfg);
        if (!client) return ESP_FAIL;
        esp_err_t err = esp_http_client_set_header(client, "Content-Type", "application/json");
        if (err == ESP_OK && auth_header)
            err = esp_http_client_set_header(client, "Authorization", auth_header);
        if (err == ESP_OK)
            err = esp_http_client_set_post_field(client, json_body, (int)strlen(json_body));
        if (err == ESP_OK) err = esp_http_client_perform(client);
        int status = esp_http_client_get_status_code(client);
        bool accepted = err == ESP_OK && status == 200 && !response.overflow &&
                        esp_http_client_is_complete_data_received(client) &&
                        response_accepted(service, response.body);
        esp_http_client_cleanup(client);

        if (accepted) {
            ESP_LOGI(TAG, "%s accepted the notification", name);
            return ESP_OK;
        }
        ESP_LOGW(TAG, "%s was not confirmed (attempt %d, HTTP %d, %s)",
                 name, attempt, status, esp_err_to_name(err));
        if (status == 429) {
            unsigned wait = response.retry_after ? response.retry_after : 60;
            blocked_until_us[service] = esp_timer_get_time() + wait * 1000000LL;
            ESP_LOGW(TAG, "%s rate limited for %u seconds", name, wait);
            break;
        }
        // A lost reply may mean that a message was sent. Never replay that POST.
        if (err != ESP_ERR_HTTP_CONNECT || attempt == 2) break;
        vTaskDelay(pdMS_TO_TICKS(1500));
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
            if (prefix[0] >= '0' && prefix[0] <= '9' && prefix[1] >= '0' && prefix[1] <= '9' &&
                prefix[2] >= '0' && prefix[2] <= '9')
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
    if (!subject || !*subject || strpbrk(subject, "\r\n") ||
        !body || !*body || !SECRET_GMAIL_APP_PASS[0] ||
        !strchr(SECRET_GMAIL_USER, '@') || !strchr(SECRET_GMAIL_TO, '@') ||
        strpbrk(SECRET_GMAIL_USER, "<> \t\r\n") || strpbrk(SECRET_GMAIL_TO, "<> \t\r\n"))
        return ESP_ERR_INVALID_ARG;

    char b64_user[128], b64_pass[128], mail_body[768];
    if (!enc_base64((const uint8_t *)SECRET_GMAIL_USER, strlen(SECRET_GMAIL_USER), b64_user, sizeof(b64_user)) ||
        !enc_base64((const uint8_t *)SECRET_GMAIL_APP_PASS, strlen(SECRET_GMAIL_APP_PASS), b64_pass, sizeof(b64_pass)) ||
        !enc_smtp_body(body, mail_body, sizeof(mail_body)))
        return ESP_ERR_INVALID_SIZE;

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

    char cmd[1280];
    esp_err_t res = ESP_FAIL;
    if (smtp_cmd(tls, NULL, "220") != ESP_OK) goto cleanup;
    if (smtp_cmd(tls, "EHLO esp32.local\r\n", "250") != ESP_OK) goto cleanup;
    if (smtp_cmd(tls, "AUTH LOGIN\r\n", "334") != ESP_OK) goto cleanup;

    if (!format(cmd, sizeof(cmd), "%s\r\n", b64_user)) goto cleanup;
    if (smtp_cmd(tls, cmd, "334") != ESP_OK) goto cleanup;

    if (!format(cmd, sizeof(cmd), "%s\r\n", b64_pass)) goto cleanup;
    if (smtp_cmd(tls, cmd, "235") != ESP_OK) goto cleanup;

    if (!format(cmd, sizeof(cmd), "MAIL FROM:<%s>\r\n", SECRET_GMAIL_USER)) goto cleanup;
    if (smtp_cmd(tls, cmd, "250") != ESP_OK) goto cleanup;

    if (!format(cmd, sizeof(cmd), "RCPT TO:<%s>\r\n", SECRET_GMAIL_TO)) goto cleanup;
    if (smtp_cmd(tls, cmd, "250") != ESP_OK) goto cleanup;

    if (smtp_cmd(tls, "DATA\r\n", "354") != ESP_OK) goto cleanup;

    if (!format(cmd, sizeof(cmd),
             "From: %s\r\nTo: %s\r\nSubject: %s\r\nContent-Type: text/plain; charset=UTF-8\r\n\r\n%s\r\n.\r\n",
             SECRET_GMAIL_USER, SECRET_GMAIL_TO, subject, mail_body)) goto cleanup;
    if (smtp_cmd(tls, cmd, "250") != ESP_OK) goto cleanup;

    smtp_cmd(tls, "QUIT\r\n", "221");
    ESP_LOGI(TAG, "Gmail accepted the notification");
    res = ESP_OK;

cleanup:
    esp_tls_conn_destroy(tls);
    return res;
}

esp_err_t notify_telegram(const char *message) {
    const char *token = SECRET_TG_BOT_TOKEN;
    const char *chat = SECRET_TG_CHAT_ID;
    size_t id_len = strspn(token, "0123456789");
    if (!id_len || token[id_len] != ':' || !valid_token(token + id_len + 1) ||
        !(chat[0] == '@' ? valid_token(chat + 1) : digits(chat[0] == '-' ? chat + 1 : chat)))
        return ESP_ERR_INVALID_ARG;

    char url[192], escaped[1024], payload[1152];
    if (!format(url, sizeof(url), "https://api.telegram.org/bot%s/sendMessage", token) ||
        !enc_json_escape(message, escaped, sizeof(escaped)) ||
        !format(payload, sizeof(payload), "{\"chat_id\":\"%s\",\"text\":\"%s\"}", chat, escaped))
        return ESP_ERR_INVALID_SIZE;
    return https_post_json(TELEGRAM, url, NULL, payload);
}

esp_err_t notify_whatsapp(const char *message) {
    const char *recipient = SECRET_WA_RECIPIENT_E164;
    if (!digits(SECRET_WA_PHONE_NUMBER_ID) || !valid_bearer(SECRET_WA_ACCESS_TOKEN) ||
        !digits(*recipient == '+' ? recipient + 1 : recipient))
        return ESP_ERR_INVALID_ARG;
    char escaped[1024], payload[1200];
    if (!enc_json_escape(message, escaped, sizeof(escaped)) ||
        !format(payload, sizeof(payload),
                "{\"messaging_product\":\"whatsapp\",\"to\":\"%s\",\"type\":\"text\","
                "\"text\":{\"body\":\"%s\"}}", recipient, escaped))
        return ESP_ERR_INVALID_SIZE;
    return https_post_json(WHATSAPP,
        "https://graph.facebook.com/v25.0/" SECRET_WA_PHONE_NUMBER_ID "/messages",
        "Bearer " SECRET_WA_ACCESS_TOKEN, payload);
}

#ifndef SECRET_DISCORD_WEBHOOK_URL
#define SECRET_DISCORD_WEBHOOK_URL ""
#endif

#ifndef PROJECT1_GMAIL_TEST
static esp_err_t notify_discord(const char *message) {
    const char prefix[] = "https://discord.com/api/webhooks/";
    const char *url = SECRET_DISCORD_WEBHOOK_URL;
    if (strncmp(url, prefix, sizeof(prefix) - 1) != 0) return ESP_ERR_INVALID_ARG;
    const char *id = url + sizeof(prefix) - 1;
    size_t len = strspn(id, "0123456789");
    if (!len || id[len] != '/' || !valid_token(id + len + 1)) return ESP_ERR_INVALID_ARG;

    char escaped[1024], payload[1152];
    if (!enc_json_escape(message, escaped, sizeof(escaped)) ||
        !format(payload, sizeof(payload),
                "{\"content\":\"%s\",\"allowed_mentions\":{\"parse\":[]}}", escaped))
        return ESP_ERR_INVALID_SIZE;
    return https_post_json(DISCORD, SECRET_DISCORD_WEBHOOK_URL "?wait=true", NULL, payload);
}

static const char *dispatch_messenger(const char *message) {
#if defined(SECRET_MESSENGER_PAGE_ID) && defined(SECRET_MESSENGER_ACCESS_TOKEN) && defined(SECRET_MESSENGER_PSID)
    const char *recipient = SECRET_MESSENGER_PSID;
    if (!recipient[0] || !SECRET_MESSENGER_ACCESS_TOKEN[0] || !SECRET_MESSENGER_PAGE_ID[0])
        return "OFF";
    if (!digits(recipient) || !digits(SECRET_MESSENGER_PAGE_ID) ||
        !valid_bearer(SECRET_MESSENGER_ACCESS_TOKEN) || strcmp(recipient, SECRET_MESSENGER_PAGE_ID) == 0)
        return "INVALID";

    char escaped[1024], payload[1200];
    if (!enc_json_escape(message, escaped, sizeof(escaped)) ||
        !format(payload, sizeof(payload),
                "{\"recipient\":{\"id\":\"%s\"},\"messaging_type\":\"UPDATE\","
                "\"message\":{\"text\":\"%s\"}}", recipient, escaped))
        return "FAIL";
    return https_post_json(MESSENGER,
        "https://graph.facebook.com/v25.0/" SECRET_MESSENGER_PAGE_ID "/messages",
        "Bearer " SECRET_MESSENGER_ACCESS_TOKEN, payload) == ESP_OK ? "OK" : "FAIL";
#else
    (void)message;
    return "OFF";
#endif
}
#endif

void notifications_dispatch_all(const alert_event_t *ev) {
    char msg[512];
    char subject[96];
    monitoring_format_message(SECRET_DEVICE_ID, ev, msg, sizeof(msg));
    if (!msg[0] || !SECRET_DEVICE_ID[0] || strpbrk(SECRET_DEVICE_ID, "\r\n") ||
        !format(subject, sizeof(subject), "[%s] Plant Alert: %s",
                SECRET_DEVICE_ID, monitoring_state_str(ev->state))) {
        ESP_LOGE(TAG, "Invalid or oversized alert");
        return;
    }

#ifdef PROJECT1_GMAIL_TEST
    static bool attempted = false;
    if (attempted) return;
    attempted = true;
    esp_err_t result = notify_gmail(subject, msg);
    ESP_LOGI(TAG, "Gmail test result: %s", result == ESP_OK ? "OK" : "FAIL");
#else
    const char *gmail = "OFF", *telegram = "OFF", *whatsapp = "OFF", *discord = "OFF";
    if (SECRET_GMAIL_USER[0] && SECRET_GMAIL_APP_PASS[0] && SECRET_GMAIL_TO[0])
        gmail = notify_gmail(subject, msg) == ESP_OK ? "OK" : "FAIL";
    if (SECRET_TG_BOT_TOKEN[0] && SECRET_TG_CHAT_ID[0])
        telegram = notify_telegram(msg) == ESP_OK ? "OK" : "FAIL";
#if defined(PROJECT1_ENABLE_WHATSAPP) && PROJECT1_ENABLE_WHATSAPP
    if (SECRET_WA_ACCESS_TOKEN[0] && SECRET_WA_PHONE_NUMBER_ID[0] && SECRET_WA_RECIPIENT_E164[0])
        whatsapp = notify_whatsapp(msg) == ESP_OK ? "OK" : "FAIL";
#endif
    if (SECRET_DISCORD_WEBHOOK_URL[0])
        discord = notify_discord(msg) == ESP_OK ? "OK" : "FAIL";
    const char *messenger = dispatch_messenger(msg);
    ESP_LOGI(TAG, "API acceptance -> Gmail:%s Telegram:%s WhatsApp:%s Discord:%s Messenger:%s",
             gmail, telegram, whatsapp, discord, messenger);
#endif
}
