#pragma once

#include <stdint.h>

/* Caller serializes updates. Times are monotonic microseconds modulo 2^32.
 * Overlap means in-flight draw calls, not simultaneous CPU execution. */
typedef struct {
    uint64_t active_us[2];
    uint64_t overlap_us;
    uint32_t calls[2];
    uint32_t core_starts[2][2];
    uint32_t previous_us;
    uint8_t active_mask;
} sv_draw_concurrency_t;

static inline void sv_draw_concurrency_advance(sv_draw_concurrency_t *stats, uint32_t now)
{
    uint32_t elapsed = now - stats->previous_us;
    for(unsigned i = 0; i < 2; ++i) {
        if(stats->active_mask & (1U << i)) stats->active_us[i] += elapsed;
    }
    if(stats->active_mask == 3U) stats->overlap_us += elapsed;
    stats->previous_us = now;
}

static inline void sv_draw_concurrency_begin(sv_draw_concurrency_t *stats,
                                            unsigned worker, unsigned core, uint32_t now)
{
    sv_draw_concurrency_advance(stats, now);
    if(worker >= 2 || core >= 2) return;
    stats->active_mask |= (uint8_t)(1U << worker);
    ++stats->calls[worker];
    ++stats->core_starts[worker][core];
}

static inline void sv_draw_concurrency_end(sv_draw_concurrency_t *stats,
                                          unsigned worker, uint32_t now)
{
    sv_draw_concurrency_advance(stats, now);
    if(worker < 2) stats->active_mask &= (uint8_t)~(1U << worker);
}
