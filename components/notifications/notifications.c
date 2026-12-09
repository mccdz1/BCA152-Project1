#include "notifications.h"
#include "encoding.h"
#include "secrets.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_tls.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TAG = "notify";
#define MAX_RETRIES 3

static esp_err_t https_post_json(const char *url,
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
            ESP_LOGI(TAG, "HTTPS POST %s -> HTTP %d", url, status);
            return ESP_OK;
        }
        ESP_LOGW(TAG, "POST %s failed (attempt %d/%d): err=%s http=%d",
                 url, attempt, MAX_RETRIES, esp_err_to_name(err), status);
        if (status == 400 || status == 401 || status == 403) break;
        vTaskDelay(pdMS_TO_TICKS(1500 * attempt));
    }
    return ESP_FAIL;
}

static esp_err_t smtp_cmd(esp_tls_t *tls, const char *cmd, const char *expect_code) {
    if (cmd) {
        if (esp_tls_conn_write(tls, cmd, strlen(cmd)) < 0) return ESP_FAIL;
    }
    char rx[256] = {0};
    int len = esp_tls_conn_read(tls, rx, sizeof(rx) - 1);
    if (len <= 0) return ESP_FAIL;
    rx[len] = '\0';
    if (strncmp(rx, expect_code, strlen(expect_code)) != 0) {
        ESP_LOGE(TAG, "SMTP unexpected reply (wanted %s): %s", expect_code, rx);
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t notify_gmail(const char *subject, const char *body) {
    esp_tls_cfg_t cfg = {
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
    };
    esp_tls_t *tls = esp_tls_init();
    if (!tls) return ESP_ERR_NO_MEM;

    if (esp_tls_conn_new_sync("smtp.gmail.com", strlen("smtp.gmail.com"), 465, &cfg, tls) <= 0) {
        ESP_LOGE(TAG, "Gmail SMTPS TLS connection failed");
        esp_tls_conn_destroy(tls);
        return ESP_FAIL;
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
    ESP_LOGI(TAG, "Gmail notification delivered");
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
    return https_post_json(url, NULL, payload);
}

esp_err_t notify_whatsapp(const char *message) {
    char url[192], auth[320], esc_msg[768], payload[1024];
    snprintf(url, sizeof(url), "https://graph.facebook.com/v21.0/%s/messages",
             SECRET_WA_PHONE_NUMBER_ID);
    snprintf(auth, sizeof(auth), "Bearer %s", SECRET_WA_ACCESS_TOKEN);
    enc_json_escape(message, esc_msg, sizeof(esc_msg));
    snprintf(payload, sizeof(payload),
             "{\"messaging_product\":\"whatsapp\",\"to\":\"%s\",\"type\":\"text\","
             "\"text\":{\"body\":\"%s\"}}",
             SECRET_WA_RECIPIENT_E164, esc_msg);
    return https_post_json(url, auth, payload);
}

esp_err_t notify_x(const char *message) {
    const char *url = "https://api.x.com/2/tweets";
    time_t now = time(NULL);
    uint32_t rnd = esp_random();

    char nonce[32], ts[24];
    snprintf(nonce, sizeof(nonce), "%08" PRIx32 "%08llx", rnd, (unsigned long long)now);
    snprintf(ts, sizeof(ts), "%lld", (long long)now);

    char params[512];
    snprintf(params, sizeof(params),
             "oauth_consumer_key=%s&oauth_nonce=%s&oauth_signature_method=HMAC-SHA1"
             "&oauth_timestamp=%s&oauth_token=%s&oauth_version=1.0",
             SECRET_X_CONSUMER_KEY, nonce, ts, SECRET_X_ACCESS_TOKEN);

    char enc_url[128], enc_params[640], base_str[1024];
    enc_url_rfc3986(url, enc_url, sizeof(enc_url));
    enc_url_rfc3986(params, enc_params, sizeof(enc_params));
    snprintf(base_str, sizeof(base_str), "POST&%s&%s", enc_url, enc_params);

    char enc_cs[128], enc_ts[128], sig_key[260];
    enc_url_rfc3986(SECRET_X_CONSUMER_SECRET, enc_cs, sizeof(enc_cs));
    enc_url_rfc3986(SECRET_X_TOKEN_SECRET, enc_ts, sizeof(enc_ts));
    snprintf(sig_key, sizeof(sig_key), "%s&%s", enc_cs, enc_ts);

    uint8_t hmac[20];
    enc_hmac_sha1((const uint8_t *)sig_key, strlen(sig_key),
                  (const uint8_t *)base_str, strlen(base_str), hmac);

    char sig_b64[64], sig_enc[96];
    enc_base64(hmac, sizeof(hmac), sig_b64, sizeof(sig_b64));
    enc_url_rfc3986(sig_b64, sig_enc, sizeof(sig_enc));

    char auth[768];
    snprintf(auth, sizeof(auth),
             "OAuth oauth_consumer_key=\"%s\", oauth_nonce=\"%s\", "
             "oauth_signature=\"%s\", oauth_signature_method=\"HMAC-SHA1\", "
             "oauth_timestamp=\"%s\", oauth_token=\"%s\", oauth_version=\"1.0\"",
             SECRET_X_CONSUMER_KEY, nonce, sig_enc, ts, SECRET_X_ACCESS_TOKEN);

    char short_msg[260], esc_msg[512], payload[540];
    snprintf(short_msg, sizeof(short_msg), "%.255s", message);
    enc_json_escape(short_msg, esc_msg, sizeof(esc_msg));
    snprintf(payload, sizeof(payload), "{\"text\":\"%s\"}", esc_msg);
    return https_post_json(url, auth, payload);
}

void notifications_dispatch_all(const alert_event_t *ev) {
    char msg[512];
    char subject[96];
    monitoring_format_message(SECRET_DEVICE_ID, ev, msg, sizeof(msg));
    snprintf(subject, sizeof(subject), "[%s] Plant Alert: %s",
             SECRET_DEVICE_ID, monitoring_state_str(ev->state));

    ESP_LOGI(TAG, "Dispatching 4-channel notification: %s", ev->reason);
    esp_err_t r_mail = notify_gmail(subject, msg);
    esp_err_t r_tg   = notify_telegram(msg);
    esp_err_t r_wa   = notify_whatsapp(msg);
    esp_err_t r_x    = notify_x(msg);

    ESP_LOGI(TAG, "Delivery summary -> Gmail:%s TG:%s WA:%s X:%s",
             r_mail == ESP_OK ? "OK" : "FAIL",
             r_tg   == ESP_OK ? "OK" : "FAIL",
             r_wa   == ESP_OK ? "OK" : "FAIL",
             r_x    == ESP_OK ? "OK" : "FAIL");
}
