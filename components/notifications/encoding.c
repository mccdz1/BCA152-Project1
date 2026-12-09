#include "encoding.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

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

void enc_url_rfc3986(const char *in, char *out, size_t out_cap) {
    static const char HEX[] = "0123456789ABCDEF";
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 1 < out_cap; i++) {
        unsigned char c = (unsigned char)in[i];
        if (isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') {
            out[j++] = (char)c;
        } else if (j + 3 < out_cap) {
            out[j++] = '%';
            out[j++] = HEX[(c >> 4) & 0xF];
            out[j++] = HEX[c & 0xF];
        } else {
            break;
        }
    }
    out[j] = '\0';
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

static uint32_t rol32(uint32_t v, int bits) { return (v << bits) | (v >> (32 - bits)); }

static void sha1_block(uint32_t h[5], const uint8_t block[64]) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
    }
    for (int i = 16; i < 80; i++) {
        w[i] = rol32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20)      { f = (b & c) | ((~b) & d); k = 0x5A827999; }
        else if (i < 40) { f = b ^ c ^ d;            k = 0x6ED9EBA1; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
        else             { f = b ^ c ^ d;            k = 0xCA62C1D6; }
        uint32_t temp = rol32(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rol32(b, 30); b = a; a = temp;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

static void sha1_compute(const uint8_t *data, size_t len, uint8_t out[20]) {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    uint8_t buf[64];
    size_t pos = 0;
    while (pos + 64 <= len) {
        sha1_block(h, data + pos);
        pos += 64;
    }
    size_t rem = len - pos;
    memset(buf, 0, sizeof(buf));
    if (rem) memcpy(buf, data + pos, rem);
    buf[rem] = 0x80;
    if (rem >= 56) {
        sha1_block(h, buf);
        memset(buf, 0, sizeof(buf));
    }
    uint64_t bits = (uint64_t)len * 8ULL;
    for (int i = 0; i < 8; i++) buf[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
    sha1_block(h, buf);
    for (int i = 0; i < 5; i++) {
        out[i * 4] = (h[i] >> 24) & 0xFF; out[i * 4 + 1] = (h[i] >> 16) & 0xFF;
        out[i * 4 + 2] = (h[i] >> 8) & 0xFF; out[i * 4 + 3] = h[i] & 0xFF;
    }
}

void enc_hmac_sha1(const uint8_t *key, size_t key_len,
                   const uint8_t *msg, size_t msg_len, uint8_t out[20]) {
    uint8_t k_pad[64] = {0};
    if (key_len > 64) sha1_compute(key, key_len, k_pad);
    else memcpy(k_pad, key, key_len);

    uint8_t inner[64 + 1024];
    if (msg_len > 1024) return;
    for (int i = 0; i < 64; i++) inner[i] = k_pad[i] ^ 0x36;
    memcpy(inner + 64, msg, msg_len);

    uint8_t ihash[20];
    sha1_compute(inner, 64 + msg_len, ihash);

    uint8_t outer[64 + 20];
    for (int i = 0; i < 64; i++) outer[i] = k_pad[i] ^ 0x5C;
    memcpy(outer + 64, ihash, 20);
    sha1_compute(outer, sizeof(outer), out);
}
