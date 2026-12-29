#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t epoch, rx_frames, tx_frames, read_errors, frame_errors;
} sv_mic_rx_uart_stats_t;

/* Latest complete V7 window. Zero frames indicate unavailable data. dma_hz measures
 * received frames per second, independently of BCLK. RMS is in thousandths of a
 * signed 16-bit PCM amplitude unit. */
typedef struct {
    uint32_t duration_us, frames, dma_hz, age_ms;
    uint32_t different_frames, left_rms_milli, right_rms_milli;
    uint16_t left_peak, right_peak;
} sv_mic_i2s_window_t;

typedef struct {
    uint32_t generation, input_rate_hz, i2s_frames, timeouts, read_errors;
    uint32_t pcm_rate_hz, samples, nonzero;
    uint16_t peak;
    sv_mic_i2s_window_t window;
} sv_mic_capture_stats_t;

/* Counter snapshots only: no UART traffic, I2S read, or PCM session required. */
esp_err_t sv_mic_rx_uart_stats(sv_mic_rx_uart_stats_t *out);
esp_err_t sv_mic_capture_stats(sv_mic_capture_stats_t *out);

#ifdef __cplusplus
}
#endif
