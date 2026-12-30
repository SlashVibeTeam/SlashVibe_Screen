#include "i2s_window.h"

#include <assert.h>
#include <stdio.h>

static void rate_test(unsigned frames, unsigned rate)
{
    sv_mic_i2s_meter_t meter = {0};
    sv_mic_i2s_snapshot_t snapshot = {0};
    const int64_t start = (int64_t)UINT32_MAX - 12000;
    int16_t slots[480];
    for (size_t i = 0; i < 480; ++i) {
        slots[i] = (i & 2) ? -4 : 4;
    }
    assert(sv_mic_i2s_observe(&meter, slots, frames, 7, start, &snapshot));
    assert(!snapshot.window.frames);
    for (unsigned i = 1; i <= 100; ++i) {
        assert(sv_mic_i2s_observe(&meter, slots, frames, 7, start + i * 5000, &snapshot)
               == (i == 100));
    }
    const int64_t end = start + 500000;
    sv_mic_i2s_window_t w = sv_mic_i2s_recent(&snapshot, 7, end + 123400);
    assert(w.frames == rate / 2 && w.duration_us == 500000 && w.dma_hz == rate);
    assert(w.left_peak == 4 && w.right_peak == 4 && w.different_frames == 0);
    assert(w.left_rms_milli == 4000 && w.right_rms_milli == 4000 && w.age_ms == 123);
    assert(!sv_mic_i2s_recent(&snapshot, 8, end).frames);
    assert(!sv_mic_i2s_recent(&snapshot, 7, end - 1).frames);
    assert(!sv_mic_i2s_recent(&snapshot, 7, end + 1000000).frames);
    for (unsigned i = 0; i < frames; ++i) {
        slots[2 * i] = 0;
        slots[2 * i + 1] = INT16_MIN;
    }
    for (unsigned i = 1; i <= 100; ++i) {
        assert(sv_mic_i2s_observe(&meter, slots, frames, 7, end + i * 5000, &snapshot)
               == (i == 100));
    }
    w = snapshot.window;
    assert(w.left_peak == 0 && w.right_peak == 32768 && w.frames == w.different_frames);
    assert(w.left_rms_milli == 0 && w.right_rms_milli == 32768000);
    assert(sv_mic_i2s_observe(&meter, NULL, 0, 7, end + 510000, &snapshot));
    assert(!snapshot.window.frames);
    assert(sv_mic_i2s_observe(&meter, slots, frames, 7, end + 520000, &snapshot));
    assert(!sv_mic_i2s_observe(&meter, slots, frames, 7, end + 530000, &snapshot));
    assert(sv_mic_i2s_observe(&meter, slots, frames, 8, end + 540000, &snapshot));
    assert(!meter.pending.frames && !snapshot.window.frames);
    assert(sv_mic_i2s_observe(&meter, slots, frames, 8, end + 740000, &snapshot));
    assert(!meter.pending.frames && !snapshot.window.frames);
}

int main(void)
{
    rate_test(160, 32000);
    rate_test(240, 48000);
    puts("I2S DMA window, stereo levels, clock wrap, timeout and generation checks passed");
}
