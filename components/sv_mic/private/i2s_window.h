#pragma once

#include "sv_mic/sv_mic_diagnostics.h"

#include <stdbool.h>
#include <stddef.h>

/* The I2S RX task is the sole writer. The first block establishes the time
 * base after startup, a timeout or a generation change. Measure samples before
 * slot selection, resampling and USB padding. Never retain raw audio pointers. */
typedef struct {
    int64_t start_us;
    int64_t last_us;
    uint32_t generation;
    uint64_t energy[2];
    sv_mic_i2s_window_t pending;
    bool seeded;
} sv_mic_i2s_meter_t;

typedef struct {
    int64_t end_us;
    uint32_t generation;
    sv_mic_i2s_window_t window;
} sv_mic_i2s_snapshot_t;

/* Publish the snapshot on true, including invalidations after a gap. On false,
 * keep the previous window. Empty input signals a read failure. Work is bounded.
 * The caller owns the state and synchronizes snapshot access. */
bool sv_mic_i2s_observe(sv_mic_i2s_meter_t *meter, const int16_t *slots, size_t frames,
                        uint32_t generation, int64_t now_us, sv_mic_i2s_snapshot_t *out);
sv_mic_i2s_window_t sv_mic_i2s_recent(const sv_mic_i2s_snapshot_t *snapshot,
                                      uint32_t generation, int64_t now_us);
