#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

bool slashvibe_key_command_token_equals(const char *lhs, const char *rhs);
esp_err_t slashvibe_key_command_parse_name(const char *name, uint32_t *out_key);

#ifdef __cplusplus
}
#endif
