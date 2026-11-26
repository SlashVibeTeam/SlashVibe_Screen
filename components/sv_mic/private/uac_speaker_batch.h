#pragma once

#include "bsp/speaker_playback.h"

typedef struct {
    size_t written;
    size_t recovered;
    bool retried;
    unsigned timeouts;
    size_t timeout_requested;
    size_t timeout_written;
    sv_speaker_write_diag_t timeout;
} sv_uac_batch_result_t;

/* The caller owns pcm until both bounded write attempts have returned. */
esp_err_t sv_uac_write_batch(sv_speaker_session_t session, const int16_t *pcm, size_t frames,
                             bool (*current)(void), sv_uac_batch_result_t *batch);
