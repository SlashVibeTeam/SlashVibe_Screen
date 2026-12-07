#pragma once

#include <stddef.h>
#include <stdint.h>
#include "bsp/speaker.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SV_SPEAKER_DMA_FRAMES 192u

enum { SV_SPEAKER_VOLUME_MAX_BPS = 10000 };

/* Nonblocking gain setting shared by all sessions. Invalid values leave the gain unchanged. */
esp_err_t sv_speaker_set_volume_bps(uint16_t volume_bps);
uint16_t sv_speaker_get_volume_bps(void);

typedef uint64_t sv_speaker_session_t;
typedef struct {
    uint32_t rate_hz;
    uint8_t channels;
    uint8_t bits_per_sample;
} sv_speaker_format_t;

/* Signed S16 PCM, one or two channels, 8..48 kHz. Mono is duplicated in the driver.
 * Zero wait polls; UINT32_MAX is invalid. A session is exclusive, including between
 * two callers with the same format. Only ESP_OK assigns the output session. */
esp_err_t sv_speaker_begin(const sv_speaker_format_t *format, uint32_t timeout_ms,
                           sv_speaker_session_t *session);
/* One frame contains one sample for each channel. Partial writes report exactly
 * how much was accepted. The buffer can be reused when this call returns. */
esp_err_t sv_speaker_write(sv_speaker_session_t session, const int16_t *pcm, size_t frames,
                           uint32_t timeout_ms, size_t *written_frames);
typedef enum {
    SV_SPEAKER_TIMEOUT_NONE,
    SV_SPEAKER_TIMEOUT_LOCK,
    SV_SPEAKER_TIMEOUT_DMA,
} sv_speaker_timeout_stage_t;

typedef struct {
    sv_speaker_timeout_stage_t stage;
    uint32_t lock_us;
    uint32_t elapsed_us;
    uint32_t dma_waits;
    uint32_t dma_completions;
} sv_speaker_write_diag_t;

/* Same write contract, with per-call observations for timeout diagnosis. */
esp_err_t sv_speaker_write_observed(sv_speaker_session_t session, const int16_t *pcm,
                                    size_t frames, uint32_t timeout_ms, size_t *written_frames,
                                    sv_speaker_write_diag_t *diag);
/* Boot-wide TX counters. Gaps are measured only between nonempty refills of one session. */
void sv_speaker_tx_timing(uint32_t *max_refill_gap_us, uint32_t *queue_overflows);

/* Wait for DMA completion within the deadline, then mute and stop. Drain timeout
 * also stops and releases the session. A hardware stop failure retains it for retry. */
esp_err_t sv_speaker_end(sv_speaker_session_t session, uint32_t timeout_ms);
/* Immediate mute/stop without waiting for the queued tail. Busy calls can be retried. */
esp_err_t sv_speaker_abort(sv_speaker_session_t session);

#ifdef __cplusplus
}
#endif
