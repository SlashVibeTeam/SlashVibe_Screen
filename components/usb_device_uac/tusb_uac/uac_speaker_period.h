#pragma once
#include <stddef.h>
#include <stdint.h>

/* Drain a full period as soon as it exists. Only an idle, still-open stream
 * may hand off a final fragment. A host Alt 0/reset cancels queued USB data. */
static inline uint16_t uac_speaker_period_read(size_t available, uint16_t period_bytes,
                                              uint16_t frame_bytes, unsigned idle_ticks,
                                              unsigned tail_ticks)
{
    if (available >= period_bytes) return period_bytes;
    if (idle_ticks < tail_ticks) return 0;
    return (uint16_t)(available - available % frame_bytes);
}
