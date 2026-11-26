#pragma once

#include <stddef.h>
#include "sv_mic/sv_mic_audio.h"

/* One instance per UAC stream. Its owner serializes reads and close. */
typedef struct {
    sv_mic_pcm_session_t session;
    sv_mic_pcm_borrow_t borrow;
    size_t offset;
} sv_uac_pcm_reader_t;

esp_err_t sv_uac_pcm_read(sv_uac_pcm_reader_t *reader, uint8_t *buffer,
                          size_t length, size_t *bytes_read);
esp_err_t sv_uac_pcm_close(sv_uac_pcm_reader_t *reader);
