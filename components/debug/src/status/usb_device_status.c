#include "sdkconfig.h"
#include "bsp/usb_device.h"
#include "usb_device_status.h"

#include <stddef.h>
#include <stdint.h>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "bsp/pogo_power.h"
#include "slashvibe_hostlink_navigation.h"
#include "slashvibe_boot_health.h"
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
#include "slashvibe_mic_control_runtime.h"
#endif
#include "sv_settings.h"
#include "usb_device_diag.h"
#include "usb_ota_session_runtime.h"

#define USB_DEVICE_STATUS_DIAG_PROTOCOL "svdbg-v2"

static sv_device_status_platform_t s_platform;
esp_err_t sv_device_status_configure(const sv_device_status_platform_t *platform)
{
    if(platform == NULL || platform->identity == NULL || platform->runtime == NULL)
        return ESP_ERR_INVALID_ARG;
    if(s_platform.identity != NULL) return s_platform.identity == platform->identity &&
        s_platform.runtime == platform->runtime ? ESP_OK : ESP_ERR_INVALID_STATE;
    s_platform = *platform;
    return ESP_OK;
}

static bsp_usb_device_status_t usb_status(void)
{
    bsp_usb_device_status_t value;
    bsp_usb_device_get_status(&value);
    return value;
}

static const char *reset_reason_name(esp_reset_reason_t reason)
{
    switch(reason) {
    case ESP_RST_POWERON:
        return "poweron";
    case ESP_RST_EXT:
        return "external";
    case ESP_RST_SW:
        return "software";
    case ESP_RST_PANIC:
        return "panic";
    case ESP_RST_INT_WDT:
        return "int_wdt";
    case ESP_RST_TASK_WDT:
        return "task_wdt";
    case ESP_RST_WDT:
        return "other_wdt";
    case ESP_RST_DEEPSLEEP:
        return "deepsleep";
    case ESP_RST_BROWNOUT:
        return "brownout";
    case ESP_RST_SDIO:
        return "sdio";
    default:
        return "unknown";
    }
}

const char *usb_device_status_reset_name(void)
{
    return reset_reason_name(esp_reset_reason());
}

static void format_sha256(char output[65], const uint8_t digest[32])
{
    static const char hex[] = "0123456789abcdef";
    for(size_t index = 0U; index < 32U; ++index) {
        output[index * 2U] = hex[digest[index] >> 4U];
        output[index * 2U + 1U] = hex[digest[index] & 0x0FU];
    }
    output[64] = '\0';
}

static void collect_identity(slashvibe_device_command_status_t *status)
{
    const esp_app_desc_t *app_desc = esp_app_get_description();
    board_pogo_power_status_t pogo_status = {0};
    board_pogo_power_get_status(&pogo_status);
    const char *pogo_state = "disabled";
    if(pogo_status.supported) {
        if(pogo_status.fault_latched) {
            pogo_state = "fault";
        } else if(pogo_status.output_enabled) {
            pogo_state = "on";
        } else {
            pogo_state = "off";
        }
    }

    if(s_platform.identity != NULL) s_platform.identity(status);
    status->diag_protocol = USB_DEVICE_STATUS_DIAG_PROTOCOL;
    status->pogo_state = pogo_state;
    status->app_name = app_desc ? app_desc->project_name : "-";
    status->app_version = app_desc ? app_desc->version : "-";
    status->app_idf_version = app_desc ? app_desc->idf_ver : "-";
    status->app_date = app_desc ? app_desc->date : "-";
    status->app_time = app_desc ? app_desc->time : "-";
    if(app_desc != NULL) {
        format_sha256(status->app_elf_sha256, app_desc->app_elf_sha256);
    } else {
        status->app_elf_sha256[0] = '\0';
    }
}

static void collect_audio(slashvibe_device_command_status_t *status)
{
    status->mic_control_start_result = ESP_ERR_NOT_SUPPORTED;
    status->mic_audio_start_result = ESP_ERR_NOT_SUPPORTED;
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
    slashvibe_mic_control_runtime_stats_t mic_stats;
    slashvibe_mic_control_runtime_get_stats(&mic_stats);
    status->mic_started = mic_stats.started;
    status->mic_session_ready = mic_stats.session_ready;
    status->mic_route_running = mic_stats.route_running;
    status->mic_control_start_result = mic_stats.control_start_result;
    status->mic_audio_start_result = mic_stats.audio_start_result;
    status->mic_connection_epoch = mic_stats.connection_epoch;
    status->mic_route_revision = mic_stats.route_revision;
    status->mic_route_generation = mic_stats.route_generation;
    status->mic_buffered_samples = mic_stats.buffered_samples;
    status->mic_uart_rx_records = mic_stats.uart_rx_records;
    status->mic_uart_rx_bytes = mic_stats.uart_rx_bytes;
    status->mic_uart_read_errors = mic_stats.uart_read_errors;
    status->mic_uart_partial_record_bytes = mic_stats.uart_partial_record_bytes;
    status->mic_i2s_frames = mic_stats.i2s_frames;
    status->mic_i2s_input_rate = mic_stats.i2s_input_rate;
    status->mic_raw_slot_samples = mic_stats.raw_slot_samples;
    status->mic_raw_left_nonzero = mic_stats.raw_left_nonzero;
    status->mic_raw_right_nonzero = mic_stats.raw_right_nonzero;
    status->mic_raw_left_peak = mic_stats.raw_left_peak;
    status->mic_raw_right_peak = mic_stats.raw_right_peak;
    status->mic_pcm_samples = mic_stats.pcm_samples;
    status->mic_pcm_nonzero = mic_stats.pcm_nonzero;
    status->mic_pcm_peak = mic_stats.pcm_peak;

    status->mic_i2s_timeouts = mic_stats.i2s_timeouts;
    status->mic_i2s_read_errors = mic_stats.i2s_read_errors;
    status->mic_audio_pool_exhaustions = mic_stats.audio_pool_exhaustions;
    status->mic_audio_ready_overflows = mic_stats.audio_ready_overflows;
    status->mic_audio_preroll_evictions = mic_stats.audio_preroll_evictions;
    status->mic_audio_consumer_conflicts = mic_stats.audio_consumer_conflicts;
    status->mic_uac_underflows = mic_stats.uac_underflows;
    status->mic_uac_discontinuities = mic_stats.uac_discontinuities;
    status->mic_sequence_gaps = mic_stats.sequence_gaps;
    status->mic_control_event_overflows = mic_stats.control_event_overflows;
    status->mic_uart_frame_errors = mic_stats.uart_frame_errors;
    status->mic_uart_cobs_errors = mic_stats.uart_protocol_errors.cobs_errors;
    status->mic_uart_oversize_records =
        mic_stats.uart_protocol_errors.oversize_records;
    status->mic_uart_short_records =
        mic_stats.uart_protocol_errors.short_records;
    status->mic_uart_version_errors =
        mic_stats.uart_protocol_errors.version_errors;
    status->mic_uart_channel_errors =
        mic_stats.uart_protocol_errors.channel_errors;
    status->mic_uart_sequence_errors =
        mic_stats.uart_protocol_errors.sequence_errors;
    status->mic_uart_length_errors =
        mic_stats.uart_protocol_errors.length_errors;
    status->mic_uart_crc_errors = mic_stats.uart_protocol_errors.crc_errors;
    status->mic_control_payload_errors = mic_stats.control_payload_errors;
    status->mic_status_records = mic_stats.status_records;
    status->mic_last_uart_activity_ms = mic_stats.last_uart_activity_ms;
    status->mic_uart_stack_low_water_bytes = mic_stats.uart_stack_low_water_bytes;
    status->mic_i2s_stack_low_water_bytes = mic_stats.i2s_stack_low_water_bytes;
    status->mic_audio_consumer = mic_stats.audio_consumer;
#endif
}

static void collect_ota(slashvibe_device_command_status_t *status)
{
    sv_ui_asset_boot_get_status(&status->ui_assets);
    for(unsigned slot = 0U; slot < 2U; ++slot) {
        if(sv_ui_asset_metadata_load(slot, &status->ui_metadata[slot],
                                    &status->ui_metadata_state[slot]) != ESP_OK)
            status->ui_metadata_state[slot] = SV_UI_ASSET_METADATA_CORRUPT;
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *configured = esp_ota_get_boot_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    sv_boot_health_status_t boot_health_status;
    sv_boot_health_get_status(&boot_health_status);
    status->ota_active = usb_ota_session_runtime_is_active();
    status->ota_running_state = boot_health_status.running_state;
    status->ota_last_invalid_partition = boot_health_status.last_invalid_partition;
    status->ota_pending_verify = boot_health_status.pending_verify;
    status->ota_health_monitor_started = boot_health_status.monitor_started;
    status->ota_recovery_detected = boot_health_status.recovery_detected;
    status->ota_recovery_notice_pending = boot_health_status.recovery_notice_pending;
    status->running_partition_label = running ? running->label : "-";
    status->configured_partition_label = configured ? configured->label : "-";
    status->next_partition_label = next ? next->label : "-";
    status->running_partition_address = running ? running->address : 0U;
    status->configured_partition_address = configured ? configured->address : 0U;
    status->next_partition_address = next ? next->address : 0U;
}

void usb_device_status_get(sv_device_query_t query, slashvibe_device_command_status_t *status, void *user_ctx)
{
    (void)user_ctx;
    if(status == NULL) return;
    switch(query) {
    case SV_DEVICE_QUERY_ID:
        collect_identity(status);
        return;
    case SV_DEVICE_QUERY_HEALTH:
    case SV_DEVICE_QUERY_STATUS: {
        if(query == SV_DEVICE_QUERY_HEALTH) {
            collect_identity(status);
            status->ui_page_name = "-";
        }
        const bsp_usb_device_status_t usb = usb_status();
        const esp_reset_reason_t reset_reason = esp_reset_reason();
        status->tinyusb_installed = usb.tinyusb_installed;
        status->mounted = usb.mounted;
        status->cdc_connected = usb.cdc_connected;
        status->reset_reason = (int)reset_reason;
        status->reset_name = reset_reason_name(reset_reason);
        status->stage = usb_device_diag_get_stage();
        status->ota_active = usb_ota_session_runtime_is_active();
        status->uptime_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
        break;
    }
    case SV_DEVICE_QUERY_OTA:
        collect_ota(status);
        return;
    case SV_DEVICE_QUERY_HEAP:
        status->heap_free = esp_get_free_heap_size();
        status->heap_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        status->heap_minimum = esp_get_minimum_free_heap_size();
        status->heap_internal_largest =
            heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
        status->heap_internal_minimum =
            heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
        status->heap_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        status->heap_psram_largest =
            heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
        status->heap_psram_minimum =
            heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
        return;
    case SV_DEVICE_QUERY_POGO: {
        board_pogo_power_status_t pogo_status;
        board_pogo_power_get_status(&pogo_status);
        status->pogo_supported = pogo_status.supported;
        status->pogo_initialized = pogo_status.initialized;
        status->pogo_output_enabled = pogo_status.output_enabled;
        status->pogo_fault_active = pogo_status.fault_active;
        status->pogo_fault_latched = pogo_status.fault_latched;
        status->pogo_en_gpio = pogo_status.en_gpio;
        status->pogo_fault_gpio = pogo_status.fault_gpio;
        return;
    }
    case SV_DEVICE_QUERY_SETTINGS: {
        sv_settings_view_t view;
        status->settings_query_result = sv_settings_read_view(&view, 0);
        if(status->settings_query_result == ESP_OK) {
            status->settings_revision = view.snapshot.revision;
            status->settings_persistence = sv_settings_persistence_name(view.persistence);
            status->settings_load_errors = view.load_errors;
            status->settings_save_errors = view.save_errors;
        }
        return;
    }
    case SV_DEVICE_QUERY_AUDIO:
        collect_audio(status);
        break;
    case SV_DEVICE_QUERY_DISPLAY: {
        usb_ota_session_runtime_status_t ota_status;
        usb_ota_session_runtime_get_status(&ota_status);
        status->ota_active = ota_status.active;
        status->ota_finished = ota_status.finished;
        status->ota_expected_size = (uint32_t)ota_status.expected_size;
        status->ota_written = (uint32_t)ota_status.written;
        status->ota_partition = ota_status.partition;
        status->ui_page_name = "-";
        status->ui_page = status->ui_focus = UINT8_MAX;
        sv_host_navigation_context_t nav;
        if(slashvibe_hostlink_last_presented(&nav)) {
            status->ui_page = nav.page;
            status->ui_page_name = sv_host_navigation_page_name(nav.page);
            status->ui_focus = nav.focus;
            status->ui_count = nav.count;
            status->ui_scroll_y = nav.scroll_y;
        }
        break;
    }
    }
    if(s_platform.runtime != NULL) s_platform.runtime(query, status);
}
