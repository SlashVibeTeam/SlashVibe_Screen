#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

static inline bool uac_speaker_mute(const int8_t mute[2])
{
    return mute[0] || mute[1];
}

/* USB Audio volume is signed 1/256 dB. Match the advertised 1 dB steps. */
static inline bool uac_speaker_volume_valid(int16_t value)
{
    return value == INT16_MIN || (value >= -50 * 256 && value <= 0 && value % 256 == 0);
}

static inline uint16_t uac_speaker_gain_q15(int16_t master, int16_t channel)
{
    /* round(32768 * 10^(-dB / 20)), indexed by attenuation. */
    static const uint16_t gain[] = {
        32768, 29205, 26029, 23198, 20675, 18427, 16423, 14637, 13045, 11627,
        10362, 9235, 8231, 7336, 6538, 5827, 5193, 4629, 4125, 3677,
        3277, 2920, 2603, 2320, 2068, 1843, 1642, 1464, 1305, 1163,
        1036, 924, 823, 734, 654, 583, 519, 463, 413, 368,
        328, 292, 260, 232, 207, 184, 164, 146, 130, 116, 104,
    };
    if (master == INT16_MIN || channel == INT16_MIN ||
        !uac_speaker_volume_valid(master) || !uac_speaker_volume_valid(channel)) {
        return 0;
    }
    return ((uint32_t)gain[-master / 256] * gain[-channel / 256] + 16384u) / 32768u;
}

enum { UAC_SPEAKER_CLOSE_LIMIT = 3 };

typedef struct {
    unsigned generation;
    unsigned close_failures;
    bool playing;
} uac_speaker_route_t;

/* The playback worker owns the route. A failed release stays pending even
 * if audio resumes, and only a new USB generation renews a spent budget. */
static inline bool uac_speaker_route_ready(uac_speaker_route_t *route, unsigned generation,
                                           bool stop, esp_err_t (*close)(void *), void *ctx)
{
    if (route->generation != generation) {
        route->generation = generation;
        route->close_failures = 0;
        stop = true;
    }
    if (!route->playing || (!stop && !route->close_failures)) {
        return true;
    }
    if (route->close_failures >= UAC_SPEAKER_CLOSE_LIMIT) {
        return false;
    }
    if (close && close(ctx) != ESP_OK) {
        ++route->close_failures;
        return false;
    }
    route->playing = false;
    route->close_failures = 0;
    return true;
}
