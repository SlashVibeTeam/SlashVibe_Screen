#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "sv_mic/sv_mic_audio.h"

/* One instance per UAC stream. Its owner serializes reads and close. */
typedef struct {
    sv_mic_pcm_session_t session;
    sv_mic_pcm_borrow_t borrow;
    size_t offset;
    uint32_t last_sequence;
    int64_t retry_after_us;
    bool resume_live;
} sv_uac_pcm_reader_t;

esp_err_t sv_uac_pcm_read(sv_uac_pcm_reader_t *reader, uint8_t *buffer,
                          size_t length, size_t *bytes_read, bool maintenance);
/* Keep live-resume state only while the host retains the same capture stream. */
esp_err_t sv_uac_pcm_close(sv_uac_pcm_reader_t *reader, bool resume_live);
