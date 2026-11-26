#pragma once

#include <stdint.h>
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"

/* Included only in the pinned IDF JPEG decoder. Both output invalidations run on
 * its task: before DMA is enqueued and after its completion, before UI handoff. */
static inline esp_err_t sv_jpeg_output_cache_sync(void *addr, size_t size, int flags)
{
    enum { CHUNK_BYTES = 4096 };
    _Static_assert(CHUNK_BYTES % CONFIG_CACHE_L2_CACHE_LINE_SIZE == 0,
                   "each chunk must contain whole PSRAM cache lines");
    if(flags != ESP_CACHE_MSYNC_FLAG_DIR_M2C || size <= CHUNK_BYTES ||
       addr == NULL || (uintptr_t)addr % CONFIG_CACHE_L2_CACHE_LINE_SIZE ||
       size % CONFIG_CACHE_L2_CACHE_LINE_SIZE) {
        return esp_cache_msync(addr, size, flags);
    }

    uint8_t *cursor = addr;
    while(size) {
        const size_t count = size < CHUNK_BYTES ? size : CHUNK_BYTES;
        esp_err_t result = esp_cache_msync(cursor, count, flags);
        if(result != ESP_OK) return result;
        cursor += count;
        size -= count;
    }
    return ESP_OK;
}

/* The wrapper above calls the SDK function before this macro is defined. */
#define esp_cache_msync(addr, size, flags) sv_jpeg_output_cache_sync((addr), (size), (flags))

/* IDF 5.5.4 requests DEFAULT for the RX/TX DMA descriptors. The V6 internal
 * DMA reserve supports byte access but lacks DEFAULT. Preserve the driver's
 * zeroing, alignment and size, and leave its PSRAM output allocation alone. */
static inline void *sv_jpeg_aligned_calloc(size_t alignment, size_t count, size_t size, uint32_t caps)
{
    if(caps == (MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_DEFAULT)) {
        caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT;
    }
    return heap_caps_aligned_calloc(alignment, count, size, caps);
}

#define heap_caps_aligned_calloc sv_jpeg_aligned_calloc
