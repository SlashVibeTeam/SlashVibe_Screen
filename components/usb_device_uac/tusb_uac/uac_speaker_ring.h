#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    size_t read_pos;
    size_t write_pos;
    size_t count;
} uac_speaker_ring_t;

/* The caller serializes access and keeps capacity and lengths frame-aligned.
 * Each write fits the capacity and retains the latest PCM on overflow. */
static inline void uac_speaker_ring_write(uac_speaker_ring_t *ring, uint8_t *storage,
                                         size_t capacity, const uint8_t *pcm, size_t bytes)
{
    const size_t until_wrap = capacity - ring->write_pos;
    const size_t first = bytes < until_wrap ? bytes : until_wrap;
    memcpy(storage + ring->write_pos, pcm, first);
    if (bytes > first) {
        memcpy(storage, pcm + first, bytes - first);
    }
    ring->write_pos = bytes < until_wrap ? ring->write_pos + bytes : bytes - until_wrap;
    ring->count += bytes;
    if (ring->count > capacity) {
        ring->count = capacity;
        ring->read_pos = ring->write_pos;
    }
}

/* A read may consume up to the current count. */
static inline void uac_speaker_ring_read(uac_speaker_ring_t *ring, const uint8_t *storage,
                                        size_t capacity, uint8_t *pcm, size_t bytes)
{
    const size_t until_wrap = capacity - ring->read_pos;
    const size_t first = bytes < until_wrap ? bytes : until_wrap;
    memcpy(pcm, storage + ring->read_pos, first);
    if (bytes > first) {
        memcpy(pcm + first, storage, bytes - first);
    }
    ring->read_pos = bytes < until_wrap ? ring->read_pos + bytes : bytes - until_wrap;
    ring->count -= bytes;
}
