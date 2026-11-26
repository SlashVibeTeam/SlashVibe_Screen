#pragma once

#include "esp_err.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Optional engineering monitoring. Utilizes public conversations between Mic and speakers; does not hold or close the shared I2S port. */
esp_err_t slashvibe_aw_speaker_playback_start(void);

typedef struct {
    uint32_t ready;
    uint32_t frames;
    uint32_t dropped;
    uint32_t write_errors;
    uint32_t last_error;
} slashvibe_aw_speaker_stats_t;
void slashvibe_aw_speaker_playback_get_stats(slashvibe_aw_speaker_stats_t *stats);

#ifdef __cplusplus
}
#endif
