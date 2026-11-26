#pragma once

#include <stdatomic.h>
#include "bsp/speaker_playback.h"
#include "driver/i2s_std.h"

#define SV_SPEAKER_DMA_DESCRIPTORS 4u

/* All fields except sent are protected by the operation lock. Only the I2S ISR
 * increments sent. The ISR does not access application data or acquire the lock. */
typedef struct {
    i2s_chan_handle_t channel;
    bool ready;
    bool enabled;
    bool preloaded;
    bool has_audio;
    bool stopping;
    sv_speaker_session_t generation;
    sv_speaker_session_t session;
    sv_speaker_format_t format;
    atomic_uint sent;
    unsigned sent_at_write;
    int64_t last_refill_us;
    atomic_uint max_refill_gap_us;
    atomic_uint tx_queue_overflows;
    esp_err_t last_error;
} sv_speaker_state_t;
extern sv_speaker_state_t sv_speaker_state;

esp_err_t sv_speaker_lock(uint32_t timeout_ms, int64_t *deadline);
void sv_speaker_unlock(esp_err_t result);
bool sv_speaker_wait(int64_t deadline);
esp_err_t sv_speaker_hw_prepare(void);
esp_err_t sv_speaker_hw_start(uint32_t rate_hz);
esp_err_t sv_speaker_hw_stop(void);
esp_err_t sv_speaker_hw_destroy(void);
