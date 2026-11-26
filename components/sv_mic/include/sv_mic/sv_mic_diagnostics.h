#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t epoch, rx_frames, tx_frames, read_errors, frame_errors;
} sv_mic_rx_uart_stats_t;

typedef struct {
    uint32_t generation, input_rate_hz, i2s_frames, timeouts, read_errors;
    uint32_t pcm_rate_hz, samples, nonzero;
    uint16_t peak;
} sv_mic_capture_stats_t;

/* Counter snapshots only: no UART traffic, I2S read, or PCM session required. */
esp_err_t sv_mic_rx_uart_stats(sv_mic_rx_uart_stats_t *out);
esp_err_t sv_mic_capture_stats(sv_mic_capture_stats_t *out);

#ifdef __cplusplus
}
#endif
