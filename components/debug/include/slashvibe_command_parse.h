#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool slashvibe_command_token_equals(const char *lhs, const char *rhs);
const char *slashvibe_command_prefixed_value(const char *text, const char *prefix);
bool slashvibe_command_parse_bool(const char *text, bool *out);
bool slashvibe_command_parse_i32(const char *text, int32_t *out);
bool slashvibe_command_parse_float(const char *text, float *out);
bool slashvibe_command_parse_index(const char *text, int max_count, int *out);

#ifdef __cplusplus
}
#endif
