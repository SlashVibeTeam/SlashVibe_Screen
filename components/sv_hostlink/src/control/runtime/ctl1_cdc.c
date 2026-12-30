#include "bsp/usb_device.h"
#include "hostlink/ctl1_cdc.h"
#include "hostlink/ctl1_queries.h"
#include "hostlink/ctl1_mic.h"
#include "ctl1_dock.h"
#include "ctl1_tx_commands.h"
#include "ctl1_imu_events.h"
#include "sdkconfig.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "sv_ctl1_stream.h"
#include "hostlink/usb_frame_tx.h"
#include "usb_cdc_runtime.h"
#include "usb_ota_session_runtime.h"
#include "slashvibe_tx_usb_ota_bridge.h"

#if SV_CTL1_TX_CONTROL_ENABLED
#include "slashvibe_mic_control_runtime.h"
#include "ctl1_streaming_session.h"
#include <inttypes.h>
#include <stdio.h>
#endif

static usb_ctl1_platform_t s_platform;
esp_err_t usb_ctl1_configure_platform(const usb_ctl1_platform_t *platform)
{
    if(platform == NULL || platform->board_name == NULL || platform->reset_name == NULL ||
       platform->cdc_connected == NULL || platform->display_ready == NULL ||
       platform->periodic_suppressed == NULL) return ESP_ERR_INVALID_ARG;
    if(s_platform.board_name != NULL) {
        return s_platform.board_name == platform->board_name &&
            s_platform.reset_name == platform->reset_name &&
            s_platform.cdc_connected == platform->cdc_connected &&
            s_platform.display_ready == platform->display_ready &&
            s_platform.streaming_active == platform->streaming_active &&
            s_platform.set_streaming == platform->set_streaming &&
            s_platform.streaming_session == platform->streaming_session &&
            s_platform.periodic_suppressed == platform->periodic_suppressed
                ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_platform = *platform;
    return ESP_OK;
}
const usb_ctl1_platform_t *usb_ctl1_platform(void) { return &s_platform; }
bool usb_ctl1_platform_ready(void) { return s_platform.board_name != NULL; }

static EXT_RAM_BSS_ATTR sv_ctl1_stream_t stream;
static sv_ctl1_dock_events_t dock_events;
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE && CONFIG_SLASHVIBE_MIC_AC710_COMPAT
static sv_ctl1_power_events_t power_events;
#endif

#if SV_CTL1_TX_CONTROL_ENABLED
static sv_ctl1_imu_events_t imu_events;

const char *sv_ctl1_imu_diag(const sv_ctl1_device_t *device, sv_ctl1_value_t args,
                            char *out, size_t size)
{
    (void)device;
    if (sv_ctl1_json_count(args)) {
        return "invalid_argument";
    }
    sv_mic_imu_snapshot_t sample;
    if (sv_mic_imu_read(&sample) != ESP_OK) {
        return "unavailable";
    }
    bool active = sample.streaming && sample.stream_generation == stream.generation &&
                  !sv_ctl1_streaming_imu_blocked();
    const sv_ctl1_imu_events_t *e = &imu_events;
    int n = snprintf(out, size,
        "{\"generation\":%" PRIu32 ",\"streaming\":%s,\"received\":%" PRIu32
        ",\"gaps\":%" PRIu32 ",\"published\":%" PRIu32 ",\"coalesced\":%" PRIu32
        ",\"usb_busy\":%" PRIu32 ",\"worker_deferred\":%" PRIu32
        ",\"max_interval_ms\":%" PRIu32 ",\"cleanup_pending\":%s,\"cleanup_failures\":%" PRIu32
        ",\"recovered\":%" PRIu32 ",\"skipped\":%" PRIu32 ",\"expired\":%" PRIu32
        ",\"exhausted\":%" PRIu32 ",\"failed\":%" PRIu32
        ",\"uart_single\":%" PRIu32 ",\"uart_double\":%" PRIu32 ",\"uart_burst\":%" PRIu32
        ",\"uart_max_bytes\":%" PRIu32 ",\"uart_max_us\":%" PRIu32 "}",
        stream.generation, active ? "true" : "false", sample.received, sample.gaps,
        e->published, e->coalesced, e->usb_busy, e->worker_deferred, e->max_interval_ms,
        sv_ctl1_streaming_cleanup_pending() ? "true" : "false", sv_ctl1_streaming_cleanup_failures(),
        e->recovered, e->skipped, e->expired, e->exhausted, e->failed,
        sample.uart_single, sample.uart_double, sample.uart_burst,
        sample.uart_max_bytes, sample.uart_max_us);
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}
#endif

uint32_t usb_ctl1_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static sv_ctl1_tx_result_t try_frame(const char *data, size_t len, uint32_t generation)
{
    esp_err_t result = sv_usb_frame_write(SV_USB_CONTROL_MESSAGE, data, len, generation, 0);
    if(result == ESP_OK) {
#if SV_CTL1_TX_CONTROL_ENABLED
        if (sv_ctl1_streaming_open_ack_sent(data, len)) {
            sv_ctl1_imu_opened(&imu_events, generation);
        }
#endif
        return SV_CTL1_TX_SENT;
    }
    if(result == ESP_ERR_NOT_FINISHED) return SV_CTL1_TX_BUSY;
    return result == ESP_FAIL ? SV_CTL1_TX_PARTIAL : SV_CTL1_TX_FAILED;
}

void usb_ctl1_reset(void)
{
    if(!usb_ctl1_platform_ready()) return;
    static const sv_ctl1_transport_t transport = {
        .generation = usb_cdc_runtime_connection_generation, .now_ms = usb_ctl1_now_ms,
        .try_frame = try_frame,
    };
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE && CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    power_events = (sv_ctl1_power_events_t){0};
#endif
    dock_events = (sv_ctl1_dock_events_t){0};
    sv_ctl1_device_t device;
    usb_ctl1_describe_device(&device);
    sv_ctl1_stream_reset(&stream, &device, &transport);
#if SV_CTL1_TX_CONTROL_ENABLED
    imu_events = (sv_ctl1_imu_events_t){0};
    sv_ctl1_streaming_reset_imu_delivery();
    sv_ctl1_streaming_poll_cleanup();
#endif
}

void usb_ctl1_receive(const uint8_t *data, size_t size)
{
    if(usb_ctl1_platform_ready()) sv_ctl1_stream_receive(&stream, data, size, usb_ctl1_now_ms());
}

bool usb_ctl1_poll(void)
{
    if(!usb_ctl1_platform_ready()) return false;
#if SV_CTL1_TX_CONTROL_ENABLED
    sv_ctl1_streaming_poll_cleanup();
#endif
    if(sv_ctl1_stream_poll(&stream)) return true;
    const bool screen_ota = usb_ota_session_runtime_is_active();
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE && CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    if(!s_platform.periodic_suppressed() && !screen_ota) {
        sv_ctl1_poll_tx_power(&power_events, &stream);
#if SV_CTL1_TX_CONTROL_ENABLED
        sv_ctl1_poll_imu(&imu_events, &stream);
#endif
    }
#endif
    /* A TX OTA reboots the controller; its USB drop is not an undock. */
    const bool ota_active = screen_ota || slashvibe_tx_usb_ota_bridge_has_recent_activity();
    if(!sv_ctl1_update_tx_dock_pause(&dock_events, ota_active, usb_ctl1_now_ms())) {
        slashvibe_tx_usb_dock_t dock;
        slashvibe_tx_usb_runtime_get_dock(&dock);
        sv_ctl1_poll_tx_dock(&dock_events, &stream, &dock);
    }
    return false;
}
uint32_t usb_ctl1_tx_failures(void) { return stream.tx_failures; }
