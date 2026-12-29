#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Maximum bytes in one CTL1 request, response or event, without HDLC overhead. */
enum { SV_CTL1_JSON_MAX = 1024 };
enum { SV_CTL1_JSON_STRING_MAX = 64 };

typedef struct {
    const char *text;
    size_t size;
} sv_ctl1_value_t;

/* Produces printable JSON, sorted by object key, in caller-owned storage. */
bool sv_ctl1_json_normalize(const char *input, char output[SV_CTL1_JSON_MAX + 1]);
sv_ctl1_value_t sv_ctl1_json_member(sv_ctl1_value_t object, const char *key);
unsigned sv_ctl1_json_count(sv_ctl1_value_t object);
/* Accept only JSON boolean literals. Leave the output untouched on failure. */
bool sv_ctl1_json_bool(sv_ctl1_value_t value, bool *out);
bool sv_ctl1_json_uint(sv_ctl1_value_t value, uint32_t *out);
