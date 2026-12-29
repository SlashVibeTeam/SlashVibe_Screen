#include "cdc_bindings.h"
#include "sv_streaming.h"
#include "usb_cdc_runtime.h"
#include "usb_cdc_dispatcher.h"
#include "usb_device_diag.h"
#include "sv_hostlink_platform.h"
#include "sv_hostlink_maintenance.h"
#include "hostlink/ctl1_cdc.h"
#include "board_profile.h"
#include "slashvibe_perf_tools.h"
#include "usb_device_state.h"
#include "usb_device_status.h"
#include "maintenance/line_bindings.h"
#include "usb_ota_binary_adapter.h"
#include "slashvibe_hall_command.h"
#include "slashvibe_tx_usb_ota_bridge.h"
#include "slashvibe_mic_ota_channel.h"

esp_err_t sv_hostlink_cdc_start(void)
{
    const usb_cdc_runtime_ops_t ops = {
        .receive = usb_cdc_dispatcher_process_bytes,
        .poll = usb_cdc_dispatcher_poll,
        .disconnect = usb_cdc_dispatcher_disconnect,
        .set_suspended = usb_cdc_dispatcher_set_suspended,
        .hostlink_timeout = usb_cdc_dispatcher_hostlink_timeout,
        .try_enable_hostlink = usb_cdc_dispatcher_try_enable_hostlink,
    };
    return usb_cdc_runtime_start(&ops, NULL);
}

static void read_display_metrics(sv_hostlink_display_metrics_t *out)
{
    sv_perf_overlay_status_t status;
    sv_perf_overlay_get_status(&status);
    *out = (sv_hostlink_display_metrics_t){
        .fps10 = status.fps10, .low10 = status.low10,
        .avg_ms10 = status.avg_ms10, .max_ms10 = status.max_ms10,
    };
}

static bool suppress_battery_events(void)
{
    return usb_device_diag_periodic_cdc_suppressed() || slashvibe_mic_ota_active() ||
           slashvibe_tx_usb_ota_bridge_is_active();
}

esp_err_t sv_hostlink_cdc_prepare(sv_hostlink_app_config_t config)
{
    if(!sv_hostlink_maintenance_ready()) return ESP_ERR_INVALID_STATE;
    static const usb_ctl1_platform_t platform = {
        .board_name = SLASHVIBE_BOARD_PROFILE_NAME,
        .reset_name = usb_device_status_reset_name,
        .cdc_connected = usb_device_state_is_cdc_connected,
        .display_ready = usb_device_state_is_main_display_started,
        .periodic_suppressed = suppress_battery_events,
        .streaming_active = sv_streaming_is_active,
        .set_streaming = sv_streaming_set_mode,
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
        .streaming_session = sv_streaming_session,
#endif
    };
    static const usb_cdc_dispatcher_ops_t dispatcher = {
        .debug_line = usb_debug_command_runtime_process_line,
        .maintenance = usb_ota_binary_adapter_receive,
        .maintenance_timeout = usb_ota_binary_adapter_timeout,
        .binary_reset = usb_ota_binary_adapter_reset,
        .binary_early_maintenance_only = usb_ota_binary_adapter_set_early_maintenance_only,
        .binary_enable_hostlink = usb_ota_binary_adapter_try_enable_hostlink,
        .hall_poll = slashvibe_hall_command_poll,
        .tx_upgrade_poll = slashvibe_tx_usb_ota_bridge_poll,
        .set_periodic_suppressed = usb_device_diag_set_periodic_cdc_suppressed,
    };
    esp_err_t result = usb_ctl1_configure_platform(&platform);
    if(result != ESP_OK) return result;
    result = sv_hostlink_set_display_metrics_reader(read_display_metrics);
    if(result != ESP_OK) return result;
    return usb_cdc_dispatcher_init_early_maintenance(config, &dispatcher);
}
