#include "hostlink/ctl1_queries.h"
#include "hostlink/ctl1_settings.h"
#include "hostlink/ctl1_mic.h"
#include "hostlink/ctl1_worker.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "bsp/board_led.h"
#include "bsp/pogo_power.h"
#include "slashvibe_action_input_port.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "slashvibe_boot_health.h"
#ifdef SLASHVIBE_UI_ASSET_OTA
#include "slashvibe_ui_asset_boot.h"
#include "slashvibe_ui_asset_metadata.h"
#endif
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

#ifdef SLASHVIBE_UI_ASSET_OTA
static const char *inspect_assets(const sv_ctl1_device_t *d, sv_ctl1_value_t args,
                                  char *out, size_t size)
{
    (void)d;
    uint32_t slot;
    if(sv_ctl1_json_count(args) != 1 ||
       !sv_ctl1_json_uint(sv_ctl1_json_member(args, "slot"), &slot) || slot > 1) {
        return "invalid_argument";
    }
    sv_ui_asset_metadata_record_t record;
    sv_ui_asset_metadata_state_t state;
    if(sv_ui_asset_metadata_load(slot, &record, &state) != ESP_OK) return "unavailable";
    if(state != SV_UI_ASSET_METADATA_VALID) {
        return written(snprintf(out, size, "{\"slot\":%" PRIu32 ",\"state\":\"%s\",\"verified\":false}",
                                slot, state == SV_UI_ASSET_METADATA_NONE ? "empty" : "corrupt"), size);
    }
    char bundle[65], assets[65];
    sv_ui_asset_hex_sha256(record.bundle_id, bundle);
    sv_ui_asset_hex_sha256(record.asset_sha256, assets);
    bool verified = record.phase == SV_UI_ASSET_PHASE_ASSETS_VERIFIED ||
                    record.phase == SV_UI_ASSET_PHASE_APP_PREPARED;
    return written(snprintf(out, size,
        "{\"slot\":%" PRIu32 ",\"state\":\"%s\",\"verified\":%s,\"bundle_sha256\":\"%s\",\"asset_sha256\":\"%s\"}",
        slot, sv_ui_asset_metadata_phase_name(state, &record), boolean(verified), bundle, assets), size);
}
#endif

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

static const sv_ctl1_method_t methods[] = {
    {"ESP32P4", "diag.board_led.read", board_led, 0},
    {"ESP32P4", "diag.device.read", device_status, 0},
    {"ESP32P4", "diag.firmware.read", sv_ctl1_firmware, 0},
    {"ESP32P4", "diag.hostlink.read", hostlink_status, 0},
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
    {"ESP32P4", "diag.i2s.read", sv_ctl1_i2s, 0},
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
#ifdef SLASHVIBE_UI_ASSET_OTA
    {"ESP32P4", "maint.assets.inspect", inspect_assets, 0},
#endif
    {"ESP32P4", "maint.ota.inspect", sv_ctl1_ota_inspect, 0},
    {"ESP32P4", "settings.screen.apply", sv_ctl1_settings_apply, 3000},
    {"ESP32P4", "settings.screen.read", sv_ctl1_settings_read, 0},
    {"ESP32P4", "sys.protocol.hello", sv_ctl1_hello, 0},
    {"ESP32P4", "sys.protocol.list", sv_ctl1_list, 0},
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE && CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    {"TX", SV_CTL1_TX_BATTERY_EVENT, NULL, 0},
    {"TX", "status.battery.read", sv_ctl1_tx_battery, 0},
    {"TX", "status.hall.read", sv_ctl1_tx_hall, 0},
#endif
};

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
