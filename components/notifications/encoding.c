#include "encoding.h"

static const char B64_TAB[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

void enc_base64(const uint8_t *in, size_t in_len, char *out, size_t out_cap) {
    size_t j = 0;
    for (size_t i = 0; i < in_len && (j + 4) < out_cap; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < in_len) v |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < in_len) v |= (uint32_t)in[i + 2];
        out[j++] = B64_TAB[(v >> 18) & 0x3F];
        out[j++] = B64_TAB[(v >> 12) & 0x3F];
        out[j++] = (i + 1 < in_len) ? B64_TAB[(v >> 6) & 0x3F] : '=';
        out[j++] = (i + 2 < in_len) ? B64_TAB[v & 0x3F] : '=';
    }
    if (j < out_cap) out[j] = '\0';
}

void enc_json_escape(const char *in, char *out, size_t out_cap) {
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 2 < out_cap; i++) {
        char c = in[i];
        if (c == '"' || c == '\\') {
            out[j++] = '\\';
            out[j++] = c;
        } else if (c == '\n') {
            out[j++] = '\\';
            out[j++] = 'n';
        } else if (c == '\r') {
            out[j++] = '\\';
            out[j++] = 'r';
        } else {
            out[j++] = c;
        }
    }
    out[j] = '\0';
}
