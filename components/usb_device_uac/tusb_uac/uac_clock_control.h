#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* V7 mono S16, 32 kHz IN. A refill adds 320 samples, so the FIFO normally
 * oscillates between depth - 320 and depth. Move TinyUSB's 31/32/33 selector
 * around the centre of that range according to the upstream PCM reserve.
 * One missing 5 ms frame moves the setpoint by 40 samples. */
static inline uint16_t uac_mic_threshold_bytes(size_t ready_samples, uint16_t fifo_bytes)
{
    const int depth = fifo_bytes / 2;
    /* Reserve the last two blocks of the 32-frame PCM preroll for bursts.
     * Near capacity allow TinyUSB its full positive rate correction. */
    if (ready_samples >= 30u * 160u) {
        return (uint16_t)depth; /* half of FIFO bytes */
    }
    const int reserve = 6 * 160;
    int threshold = depth - 160 + (reserve - (int)ready_samples) / 4;
    /* In the normal range leave room for nominal/short packets. */
    const int low = depth - 320 + 48;
    if (threshold < low) {
        threshold = low;
    }
    if (threshold > depth - 32) {
        threshold = depth - 32;
    }
    return (uint16_t)(threshold * 2);
}

/* The speaker worker is paced by I2S. USB feedback remains the primary
 * controller. Correct sustained residual drift only, at most one sample per
 * 16 periods (326 ppm at 192 samples). Never wait to collect a correction. */
typedef struct {
    int streak;
} uac_speaker_clock_t;

static inline int uac_speaker_adjust(uac_speaker_clock_t *clock, size_t ready, size_t period)
{
    int direction = ready < period + period / 4 ? -1 :
                    ready > 2 * period + period / 4 ? 1 : 0;
    if (direction == 0 || clock->streak * direction < 0) {
        clock->streak = 0;
    }
    clock->streak += direction;
    if (clock->streak * direction < 16) {
        return 0;
    }
    clock->streak = 0;
    return direction;
}

/* Mono S16 starts with two periods buffered and allows a short trailing packet after idle.
 * Return the sample delta so the caller can adjust the read size before interpolation. */
static inline int uac_speaker_adjust_read(uac_speaker_clock_t *clock, bool playing, bool idle,
                                          size_t available, uint16_t period_bytes, uint16_t *count)
{
    if (!playing || idle) {
        clock->streak = 0;
        if (!playing && !idle && available < 2u * period_bytes) {
            *count = 0;
        }
        return 0;
    }
    if (*count != period_bytes) {
        return 0;
    }
    const int frames = period_bytes / sizeof(int16_t);
    int skew = uac_speaker_adjust(clock, available / sizeof(int16_t), frames);
    *count = (uint16_t)((frames + skew) * sizeof(int16_t));
    return skew;
}

/* Consume period + skew samples and produce exactly period. Preserve both
 * endpoints and spread a single sample of correction over the block. Walk
 * backwards for expansion so neither interpolation overwrites unread input. */
static inline void uac_speaker_interpolate(int16_t *pcm, int period, int skew)
{
    const int span = period - 1;
    for (int j = 1; j <= span; ++j) {
        const int i = skew < 0 ? period - j : j;
        if (i == span) {
            pcm[i] = pcm[i + skew];
        } else {
            const int32_t mix = (span - i) * pcm[i] + i * pcm[i + skew];
            pcm[i] = (int16_t)(mix / span);
        }
    }
}
