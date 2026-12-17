#pragma once
#include <stddef.h>
#include <stdint.h>

void enc_base64(const uint8_t *in, size_t in_len, char *out, size_t out_cap);
void enc_json_escape(const char *in, char *out, size_t out_cap);
