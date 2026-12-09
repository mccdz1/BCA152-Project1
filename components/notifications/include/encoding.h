#pragma once
#include <stddef.h>
#include <stdint.h>

void enc_base64(const uint8_t *in, size_t in_len, char *out, size_t out_cap);
void enc_hmac_sha1(const uint8_t *key, size_t key_len,
                   const uint8_t *msg, size_t msg_len, uint8_t out[20]);
void enc_url_rfc3986(const char *in, char *out, size_t out_cap);
void enc_json_escape(const char *in, char *out, size_t out_cap);
