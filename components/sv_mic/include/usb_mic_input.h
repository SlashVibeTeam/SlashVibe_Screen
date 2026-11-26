#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The startup layer calls serially once; work threads retrieve/fill frames through the existing PCM session, using the BSP UAC port directly. */
esp_err_t usb_mic_input_start(bool (*maintenance_active)(void));

typedef struct {
    uint32_t usb_bytes;
    uint32_t fifo_need_peak;
    uint32_t feedback_packets;
    uint32_t feedback_value;
    uint32_t received_frames;
    uint32_t written_frames;
    uint32_t peak;
    uint32_t errors;
    esp_err_t last_error;
    uint32_t full_batches;
    uint32_t short_batches;
    uint32_t retries;
    uint32_t recovered;
    uint32_t max_refill_gap_us;
    uint32_t tx_queue_overflows;
    uint32_t timeout_stage;
    uint32_t timeout_requested;
    uint32_t timeout_written;
    uint32_t timeout_lock_us;
    uint32_t timeout_elapsed_us;
    uint32_t timeout_dma_waits;
    uint32_t timeout_dma_completions;
} sv_uac_speaker_stats_t;

void sv_uac_speaker_read_stats(sv_uac_speaker_stats_t *stats);

#ifdef __cplusplus
}
#endif
