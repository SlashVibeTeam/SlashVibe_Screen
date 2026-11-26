#pragma once

#include <stdbool.h>
#include "esp_err.h"

typedef struct {
    const char *running;
    const char *configured;
    const char *health;
    bool pending_verify;
} sv_ota_inspection_t;

/* Read current bootloader facts; no writes, activation or image validation. */
esp_err_t sv_ota_inspect(sv_ota_inspection_t *out);
