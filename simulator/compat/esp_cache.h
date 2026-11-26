#pragma once

#include <stddef.h>

#include "esp_err.h"

#define ESP_CACHE_MSYNC_FLAG_DIR_M2C 0U
#define ESP_CACHE_MSYNC_FLAG_DIR_C2M 0U
#define ESP_CACHE_MSYNC_FLAG_UNALIGNED 0U

static inline esp_err_t esp_cache_msync(void *address,
                                       size_t size,
                                       unsigned flags)
{
    (void)address;
    (void)size;
    (void)flags;
    return ESP_OK;
}
