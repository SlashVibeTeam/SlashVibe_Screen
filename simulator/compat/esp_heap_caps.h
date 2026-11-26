#pragma once

#include <stddef.h>
#include <stdlib.h>

#define MALLOC_CAP_SPIRAM 0U
#define MALLOC_CAP_INTERNAL 0U
#define MALLOC_CAP_8BIT 0U

static inline void *heap_caps_malloc(size_t size, unsigned caps)
{
    (void)caps;
    return malloc(size);
}

static inline void *heap_caps_aligned_alloc(size_t alignment,
                                            size_t size,
                                            unsigned caps)
{
    (void)caps;
    void *allocation = NULL;
    return posix_memalign(&allocation, alignment, size) == 0 ? allocation : NULL;
}

static inline void heap_caps_free(void *allocation)
{
    free(allocation);
}
