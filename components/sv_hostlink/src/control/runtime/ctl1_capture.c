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
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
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
