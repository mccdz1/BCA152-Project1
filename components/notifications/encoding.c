#include "encoding.h"
#include <string.h>

bool valid_discord_webhook(const char *url) {
    const char prefix[] = "https://discord.com/api/webhooks/";
    if (!url || strncmp(url, prefix, sizeof(prefix) - 1) != 0) return false;
    const char *id = url + (sizeof(prefix) - 1);
    size_t n = strspn(id, "0123456789");
    if (!n || id[n] != '/') return false;
    const char *token = id + n + 1;
    const char *allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.";
    return *token && token[strspn(token, allowed)] == '\0';
}

static const char B64_TAB[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

bool enc_base64(const uint8_t *in, size_t in_len, char *out, size_t out_cap) {
    if (!out || !out_cap) return false;
    out[0] = '\0';
    if (!in || in_len > ((out_cap - 1) / 4) * 3) return false;
    size_t j = 0;
    for (size_t i = 0; i < in_len; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < in_len) v |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < in_len) v |= (uint32_t)in[i + 2];
        out[j++] = B64_TAB[(v >> 18) & 0x3F];
        out[j++] = B64_TAB[(v >> 12) & 0x3F];
        out[j++] = (i + 1 < in_len) ? B64_TAB[(v >> 6) & 0x3F] : '=';
        out[j++] = (i + 2 < in_len) ? B64_TAB[v & 0x3F] : '=';
    }
    out[j] = '\0';
    return true;
}

bool enc_json_escape(const char *in, char *out, size_t out_cap) {
    static const char hex[] = "0123456789abcdef";
    if (!out || !out_cap) return false;
    out[0] = '\0';
    if (!in) return false;
    size_t j = 0;
    while (*in) {
        unsigned char c = (unsigned char)*in++;
        const char *escaped;
        char buf[7] = {0};
        switch (c) {
            case '"':  escaped = "\\\""; break;
            case '\\': escaped = "\\\\"; break;
            case '\n': escaped = "\\n"; break;
            case '\r': escaped = "\\r"; break;
            case '\t': escaped = "\\t"; break;
            default:
                if (c < 32) {
                    memcpy(buf, "\\u00", 4);
                    buf[4] = hex[c >> 4];
                    buf[5] = hex[c & 15];
                } else {
                    buf[0] = (char)c;
                }
                escaped = buf;
        }
        size_t n = strlen(escaped);
        if (n >= out_cap - j) {
            out[0] = '\0';
            return false;
        }
        memcpy(out + j, escaped, n);
        j += n;
    }
    out[j] = '\0';
    return true;
}

// SMTP DATA requires CRLF and an extra dot at the start of dot-prefixed lines.
bool enc_smtp_body(const char *in, char *out, size_t out_cap) {
    if (!out || !out_cap) return false;
    out[0] = '\0';
    if (!in) return false;
    size_t j = 0;
    bool start = true;
    while (*in) {
        char c = *in++;
        bool newline = c == '\r' || c == '\n';
        bool double_dot = start && c == '.';
        if ((newline || double_dot ? 2u : 1u) >= out_cap - j) {
            out[0] = '\0';
            return false;
        }
        if (newline) {
            if (c == '\r' && *in == '\n') ++in;
            out[j++] = '\r';
            out[j++] = '\n';
        } else {
            if (double_dot) out[j++] = '.';
            out[j++] = c;
        }
        start = newline;
    }
    out[j] = '\0';
    return true;
}
