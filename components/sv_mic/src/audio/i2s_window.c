#include "i2s_window.h"

#include <math.h>

enum { WINDOW_US = 500000, STALE_US = 1000000, MAX_GAP_US = 100000 };

static uint32_t rms_milli(uint64_t sum, uint32_t frames)
{
    return (uint32_t)(sqrt((double)sum / frames) * 1000.0 + 0.5);
}

bool sv_mic_i2s_observe(sv_mic_i2s_meter_t *meter, const int16_t *slots, size_t frames,
                        uint32_t generation, int64_t now_us, sv_mic_i2s_snapshot_t *out)
{
    if (!slots || !frames || frames > UINT32_MAX - meter->pending.frames) {
        *meter = (sv_mic_i2s_meter_t){0};
        *out = (sv_mic_i2s_snapshot_t){0};
        return true;
    }
    if (!meter->seeded || meter->generation != generation || now_us < meter->last_us ||
        now_us - meter->last_us > MAX_GAP_US) {
        *meter = (sv_mic_i2s_meter_t){
            .start_us = now_us, .last_us = now_us, .generation = generation, .seeded = true,
        };
        *out = (sv_mic_i2s_snapshot_t){0};
        return true;
    }

    sv_mic_i2s_window_t *w = &meter->pending;
    meter->last_us = now_us;
    w->frames += (uint32_t)frames;
    for (size_t n = 0; n < frames; ++n) {
        const int32_t l = slots[2 * n];
        const int32_t r = slots[2 * n + 1];
        const uint16_t lp = (uint16_t)(l < 0 ? -l : l);
        const uint16_t rp = (uint16_t)(r < 0 ? -r : r);
        if (lp > w->left_peak) {
            w->left_peak = lp;
        }
        if (rp > w->right_peak) {
            w->right_peak = rp;
        }
        meter->energy[0] += (uint64_t)(l * l);
        meter->energy[1] += (uint64_t)(r * r);
        w->different_frames += l != r;
    }
    if (now_us - meter->start_us < WINDOW_US) {
        return false;
    }
    w->duration_us = (uint32_t)(now_us - meter->start_us);
    w->dma_hz = (uint32_t)(((uint64_t)w->frames * 1000000u + w->duration_us / 2) / w->duration_us);
    w->left_rms_milli = rms_milli(meter->energy[0], w->frames);
    w->right_rms_milli = rms_milli(meter->energy[1], w->frames);
    *out = (sv_mic_i2s_snapshot_t){.end_us = now_us, .generation = generation, .window = *w};
    meter->start_us = now_us;
    meter->energy[0] = meter->energy[1] = 0;
    meter->pending = (sv_mic_i2s_window_t){0};
    return true;
}

sv_mic_i2s_window_t sv_mic_i2s_recent(const sv_mic_i2s_snapshot_t *snapshot,
                                      uint32_t generation, int64_t now_us)
{
    const int64_t age = now_us - snapshot->end_us;
    if (!snapshot->window.frames || snapshot->generation != generation ||
        age < 0 || age >= STALE_US) {
        return (sv_mic_i2s_window_t){0};
    }
    sv_mic_i2s_window_t out = snapshot->window;
    out.age_ms = (uint32_t)(age / 1000);
    return out;
}
