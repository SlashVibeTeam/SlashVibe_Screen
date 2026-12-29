#include "hostlink/ctl1_mic.h"
#include "sv_mic/sv_mic_diagnostics.h"

#include <inttypes.h>
#include <stdio.h>

const char *sv_ctl1_rx_uart(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)device;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    sv_mic_rx_uart_stats_t v;
    if(sv_mic_rx_uart_stats(&v) != ESP_OK) return "unavailable";
    int n = snprintf(out, size, "{\"epoch\":%" PRIu32 ",\"rx_frames\":%" PRIu32 ",\"tx_frames\":%" PRIu32
                     ",\"read_errors\":%" PRIu32 ",\"frame_errors\":%" PRIu32 "}",
                     v.epoch, v.rx_frames, v.tx_frames, v.read_errors, v.frame_errors);
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

const char *sv_ctl1_i2s(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)device;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    sv_mic_capture_stats_t v;
    if(sv_mic_capture_stats(&v) != ESP_OK) return "unavailable";
    int n = snprintf(out, size, "{\"generation\":%" PRIu32 ",\"rate_hz\":%" PRIu32 ",\"frames\":%" PRIu32
                     ",\"timeouts\":%" PRIu32 ",\"errors\":%" PRIu32 "}",
                     v.generation, v.input_rate_hz, v.i2s_frames, v.timeouts, v.read_errors);
    if (n < 0 || (size_t)n >= size) {
        return "too_large";
    }
    const sv_mic_i2s_window_t *w = &v.window;
    if (!w->frames) {
        return NULL;
    }
    const size_t used = (size_t)n - 1; /* Append the optional window before the closing brace. */
    n = snprintf(out + used, size - used,
        ",\"window\":{\"duration_us\":%" PRIu32 ",\"frames\":%" PRIu32
        ",\"dma_hz\":%" PRIu32 ",\"age_ms\":%" PRIu32
        ",\"left_peak\":%u,\"right_peak\":%u,\"left_rms_milli\":%" PRIu32
        ",\"right_rms_milli\":%" PRIu32 ",\"different_frames\":%" PRIu32 "}}",
        w->duration_us, w->frames, w->dma_hz, w->age_ms,
        (unsigned)w->left_peak, (unsigned)w->right_peak,
        w->left_rms_milli, w->right_rms_milli, w->different_frames);
    return n >= 0 && (size_t)n < size - used ? NULL : "too_large";
}

const char *sv_ctl1_pcm(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)device;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    sv_mic_capture_stats_t v;
    if(sv_mic_capture_stats(&v) != ESP_OK) return "unavailable";
    int n = snprintf(out, size, "{\"generation\":%" PRIu32 ",\"rate_hz\":%" PRIu32 ",\"samples\":%" PRIu32
                     ",\"nonzero\":%" PRIu32 ",\"peak\":%u}",
                     v.generation, v.pcm_rate_hz, v.samples, v.nonzero, (unsigned)v.peak);
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}
