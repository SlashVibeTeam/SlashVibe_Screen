#include "uac_speaker_batch.h"

esp_err_t sv_uac_write_batch(sv_speaker_session_t session, const int16_t *pcm, size_t frames,
                             bool (*current)(void), sv_uac_batch_result_t *batch)
{
    /* First deadline covers a normal write. Allow two more 6 ms DMA periods
     * for a timed-out suffix. Never amplify or submit the accepted prefix again. */
    static const uint32_t wait_ms[] = {20, 12};
    *batch = (sv_uac_batch_result_t){0};
    for (unsigned attempt = 0; attempt < sizeof(wait_ms) / sizeof(wait_ms[0]); ++attempt) {
        if (!current()) return ESP_ERR_INVALID_STATE;
        const size_t remaining = frames - batch->written;
        size_t accepted = 0;
        sv_speaker_write_diag_t diag;
        batch->retried = attempt != 0;
        esp_err_t err = sv_speaker_write_observed(session, pcm + batch->written, remaining,
                                                  wait_ms[attempt], &accepted, &diag);
        if (accepted > remaining) return ESP_ERR_INVALID_SIZE;
        batch->written += accepted;
        if (attempt) batch->recovered = accepted;
        if (err != ESP_ERR_TIMEOUT)
            return err == ESP_OK && accepted != remaining ? ESP_ERR_INVALID_SIZE : err;
        ++batch->timeouts;
        batch->timeout = diag;
        batch->timeout_requested = remaining;
        batch->timeout_written = accepted;
        if (batch->written == frames) return ESP_OK;
    }
    return ESP_ERR_TIMEOUT;
}
