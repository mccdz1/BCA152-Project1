#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// All encoders include the final NUL in out_cap. Never use partial output.
bool enc_base64(const uint8_t *in, size_t in_len, char *out, size_t out_cap);
bool enc_json_escape(const char *in, char *out, size_t out_cap);
bool enc_smtp_body(const char *in, char *out, size_t out_cap);
bool valid_discord_webhook(const char *url);
