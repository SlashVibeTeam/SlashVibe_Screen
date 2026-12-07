#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/* Run once before starting any task that may write device data. */
esp_err_t sv_partition_layout_init(void);

/* Copy the measured digest after a successful layout check. */
bool sv_partition_layout_read_sha256(uint8_t digest[32]);
uint32_t sv_partition_layout_app_capacity(void);
