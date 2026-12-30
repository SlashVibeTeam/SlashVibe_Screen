#include "hostlink/ctl1_queries.h"
#include "hostlink/ctl1_settings.h"
#include "hostlink/ctl1_mic.h"
#include "ctl1_dock.h"
#include "hostlink/ctl1_worker.h"
#include "ctl1_tx_commands.h"
#include "ctl1_imu_events.h"
#if SV_CTL1_TX_USB_ENABLED
#include "bsp/mic_tx_usb.h"
#endif

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "bsp/board_led.h"
#include "bsp/pogo_power.h"
#include "slashvibe_action_input_port.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "slashvibe_boot_health.h"
#include "slashvibe_hostlink.h"
#include "hostlink/ctl1_cdc.h"

static const char *boolean(bool b) { return b ? "true" : "false"; }

static const char *written(int length, size_t size)
{
    return length >= 0 && (size_t)length < size ? NULL : "too_large";
}

static const char *board_led(const sv_ctl1_device_t *d, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)d;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    board_led_status_t led;
    esp_err_t status = board_led_get_status(&led);
    if(status != ESP_OK) return status == ESP_FAIL ? "io_error" : "unavailable";
    return written(snprintf(out, size, "{\"enabled\":%s}", boolean(led.enabled)), size);
}

static const char *device_status(const sv_ctl1_device_t *d, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)d;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    return written(snprintf(out, size,
        "{\"uptime_ms\":%" PRIu32 ",\"reset\":\"%s\",\"usb_connected\":%s,\"display_ready\":%s}",
        usb_ctl1_now_ms(), usb_ctl1_platform()->reset_name(), boolean(usb_ctl1_platform()->cdc_connected()),
        boolean(usb_ctl1_platform()->display_ready())), size);
}

static const char *hostlink_status(const sv_ctl1_device_t *d, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)d;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    slashvibe_hostlink_runtime_stats_t stats;
    slashvibe_hostlink_get_runtime_stats(&stats);
    uint32_t errors = stats.parse_error_count + stats.mc_parse_error_count +
                      stats.snapshot_parse_error_count + stats.snapshot_invalid_frame_count +
                      stats.snapshot_too_large_count;
    return written(snprintf(out, size,
        "{\"connected\":%s,\"generation\":%" PRIu32 ",\"ready\":%s,\"rx_errors\":%" PRIu32 "}",
        boolean(usb_ctl1_platform()->cdc_connected()), stats.session_generation,
        boolean(stats.protocol_ready), errors), size);
}

static const char *memory_status(const sv_ctl1_device_t *d, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)d;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    return written(snprintf(out, size,
        "{\"free_internal\":%zu,\"largest_internal\":%zu,\"free_psram\":%zu}",
        heap_caps_get_free_size(internal), heap_caps_get_largest_free_block(internal),
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)), size);
}

static const char *input_status(const sv_ctl1_device_t *d, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)d;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    slashvibe_action_input_port_snapshot_t input;
    slashvibe_action_input_port_snapshot(&input);
    uint32_t dropped = input.rejected_full + input.rejected_not_ready +
                       input.rejected_host_asleep + input.discarded_stale;
    return written(snprintf(out, size,
        "{\"depth\":%" PRIu32 ",\"submitted\":%" PRIu32 ",\"consumed\":%" PRIu32 ",\"dropped\":%" PRIu32 "}",
        input.depth, input.submitted, input.consumed, dropped), size);
}

static const char *pogo_status(const sv_ctl1_device_t *d, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)d;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    board_pogo_power_status_t power;
    board_pogo_power_get_status(&power);
    if(!power.initialized || !power.supported) return "unavailable";
    return written(snprintf(out, size, "{\"enabled\":%s,\"fault\":%s,\"latched\":%s}",
        boolean(power.output_enabled), boolean(power.fault_active), boolean(power.fault_latched)), size);
}


static const char *display_mode_reply(char *out, size_t size, bool streaming)
{
    return written(snprintf(out, size, "{\"mode\":\"%s\"}",
                            streaming ? "streaming" : "agent_monitor"), size);
}

static const char *display_mode_read(const sv_ctl1_device_t *d, sv_ctl1_value_t args,
                                    char *out, size_t size)
{
    (void)d;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    if(!usb_ctl1_platform()->streaming_active) return "unavailable";
    return display_mode_reply(out, size, usb_ctl1_platform()->streaming_active());
}

static const char *display_mode_set(const sv_ctl1_device_t *d, sv_ctl1_value_t args,
                                   char *out, size_t size)
{
    (void)d;
    if(sv_ctl1_json_count(args) != 1) return "invalid_argument";
    const sv_ctl1_value_t mode = sv_ctl1_json_member(args, "mode");
    const char streaming[] = "\"streaming\"";
    const char monitor[] = "\"agent_monitor\"";
    bool enable = mode.size == sizeof(streaming) - 1 && memcmp(mode.text, streaming, mode.size) == 0;
    if(!enable && !(mode.size == sizeof(monitor) - 1 && memcmp(mode.text, monitor, mode.size) == 0))
        return "invalid_argument";
    if(!usb_ctl1_platform()->set_streaming) return "unavailable";
    esp_err_t result = usb_ctl1_platform()->set_streaming(enable);
    if(result == ESP_ERR_TIMEOUT) return "timeout";
    if(result == ESP_ERR_NOT_FINISHED) return "busy";
    if(result != ESP_OK) return "unavailable";
    return display_mode_reply(out, size, enable);
}

/* Radio requests and wired passthrough share one worker. Synchronous snapshots and events
 * keep their zero timeout. */
#define TX_REQUEST(name, handler) {"TX", name, sv_ctl1_##handler, SV_CTL1_TX_BUDGET_MS}
static const sv_ctl1_method_t methods[] = {
    {"ESP32P4", "diag.board_led.read", board_led, 0},
    {"ESP32P4", "diag.device.read", device_status, 0},
    {"ESP32P4", "diag.firmware.read", sv_ctl1_firmware, 0},
    {"ESP32P4", "diag.hostlink.read", hostlink_status, 0},
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
    {"ESP32P4", "diag.i2s.read", sv_ctl1_i2s, 0},
#if SV_CTL1_TX_CONTROL_ENABLED
    {"ESP32P4", "diag.imu.read", sv_ctl1_imu_diag, 0},
#endif
#endif
    {"ESP32P4", "diag.input.read", input_status, 0},
    {"ESP32P4", "diag.memory.read", memory_status, 0},
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
    {"ESP32P4", "diag.pcm.read", sv_ctl1_pcm, 0},
#endif
    {"ESP32P4", "diag.pogo.read", pogo_status, 0},
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
    {"ESP32P4", "diag.rx_uart.read", sv_ctl1_rx_uart, 0},
#endif
    {"ESP32P4", "diag.settings.read", sv_ctl1_settings_diag, 0},
    {"ESP32P4", "display.mode.read", display_mode_read, 0},
    {"ESP32P4", "display.mode.set", display_mode_set, 1500},
    {"ESP32P4", "maint.ota.inspect", sv_ctl1_ota_inspect, 0},
    {"ESP32P4", "settings.screen.apply", sv_ctl1_settings_apply, 3000},
    {"ESP32P4", "settings.screen.read", sv_ctl1_settings_read, 0},
    {"ESP32P4", "sys.protocol.hello", sv_ctl1_hello, 0},
    {"ESP32P4", "sys.protocol.list", sv_ctl1_list, 0},
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE && CONFIG_SLASHVIBE_MIC_AC710_COMPAT
#if SV_CTL1_TX_CONTROL_ENABLED
    TX_REQUEST("diag.cursor.read", tx_cursor_read),
    TX_REQUEST("diag.link.ping", tx_ping),
    TX_REQUEST("haptic.custom.play", haptic_play_custom),
    TX_REQUEST("haptic.effect.play", haptic_play),
    TX_REQUEST("haptic.effect.read", haptic_state_read),
    TX_REQUEST("haptic.effect.stop", haptic_stop),
    TX_REQUEST("imu.calibration.cancel", imu_calibration_cancel),
    TX_REQUEST("imu.calibration.read", imu_calibration_read),
    TX_REQUEST("imu.calibration.restart", imu_calibration_restart),
    TX_REQUEST("imu.calibration.start", imu_calibration_start),
    {"TX", SV_CTL1_IMU_EVENT, NULL, 0},
    {"TX", "imu.sample.read", sv_ctl1_imu_sample_read, 0},
    TX_REQUEST("imu.stream.close", imu_stream_close),
    TX_REQUEST("imu.stream.open", imu_stream_open),
    TX_REQUEST("imu.stream.read", imu_stream_read),
    TX_REQUEST("settings.haptic.read", haptic_enabled_read),
    TX_REQUEST("settings.haptic.set", haptic_enabled_set),
    TX_REQUEST("settings.inactivity.read", tx_inactivity_read),
    TX_REQUEST("settings.inactivity.set", tx_inactivity_set),
    TX_REQUEST("settings.led.read", tx_led_read),
    TX_REQUEST("settings.led.set", tx_led_set),
#endif
    {"TX", SV_CTL1_TX_BATTERY_EVENT, NULL, 0},
    {"TX", "status.battery.read", sv_ctl1_tx_battery, 0},
#if SV_CTL1_TX_CONTROL_ENABLED
    TX_REQUEST("status.battery.refresh", tx_battery_refresh),
#endif
#endif
    {"TX", SV_CTL1_TX_DOCK_EVENT, NULL, 0},
    {"TX", SV_CTL1_TX_DOCK_READ, sv_ctl1_tx_dock, 0},
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE && CONFIG_SLASHVIBE_MIC_AC710_COMPAT
#if CONFIG_SLASHVIBE_TX_HALL
    {"TX", "status.hall.read", sv_ctl1_tx_hall, 0},
#endif
#if SV_CTL1_TX_CONTROL_ENABLED
    TX_REQUEST("status.voltage.read", tx_voltage_read),
#endif
#endif
#if SV_CTL1_TX_USB_ENABLED
    {"TX", "usb.control.capabilities", sv_ctl1_tx_usb_capabilities, 0},
    {"TX", "usb.control.exchange", sv_ctl1_tx_usb_exchange, BSP_MIC_TX_USB_CONTROL_TIMEOUT_MS},
#endif
};
#undef TX_REQUEST

static bool read_recovery_evidence(bool *recovered, const char **last_invalid)
{
    sv_boot_health_status_t health;
    sv_boot_health_get_status(&health);
    if(!health.initialized) return false;
    *recovered = health.recovery_detected;
    *last_invalid = health.last_invalid_partition;
    return true;
}

void usb_ctl1_describe_device(sv_ctl1_device_t *device)
{
    const esp_app_desc_t *app = esp_app_get_description();
    *device = (sv_ctl1_device_t){
        .worker = &sv_ctl1_action_worker, .mode = "application", .board = usb_ctl1_platform()->board_name, .firmware = app->version,
        .application = app->project_name, .read_recovery_evidence = read_recovery_evidence,
        .idf = app->idf_ver, .elf_sha256 = app->app_elf_sha256,
        .methods = methods, .method_count = sizeof(methods)/sizeof(methods[0]),
    };
}
