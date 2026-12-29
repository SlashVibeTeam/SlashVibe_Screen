#pragma once

#include "bsp/speaker_playback.h"

/* Only the speaker worker owns this state. Limit hardware recovery to one
 * preparation per open cycle. No PCM has been handed over at this point. */
typedef struct {
    sv_speaker_session_t session;
    bool prepared_again;
} sv_uac_speaker_session_t;

static inline esp_err_t sv_uac_speaker_open(sv_uac_speaker_session_t *owner, uint32_t rate_hz,
                                            bool (*current)(void))
{
    const sv_speaker_format_t format = {
        .rate_hz = rate_hz, .channels = 1, .bits_per_sample = 16,
    };
    esp_err_t result = sv_speaker_begin(&format, 48, &owner->session);
    if (result == ESP_OK || result == ESP_ERR_TIMEOUT || owner->prepared_again || !current()) {
        return result;
    }
    sv_speaker_status_t status;
    if (sv_speaker_status(&status) != ESP_OK || status.ready || status.active_session) {
        return result;
    }
    owner->prepared_again = true;
    result = sv_speaker_init();
    if (result != ESP_OK) {
        return result;
    }
    /* Do not spend a second 48 ms acquisition budget on this batch. */
    return current() ? sv_speaker_begin(&format, 0, &owner->session) : ESP_ERR_INVALID_STATE;
}

static inline esp_err_t sv_uac_speaker_close(sv_uac_speaker_session_t *owner)
{
    if (owner->session) {
        esp_err_t result = sv_speaker_abort(owner->session);
        if (result != ESP_OK) {
            return result;
        }
    }
    *owner = (sv_uac_speaker_session_t){0};
    return ESP_OK;
}
