#include "slashvibe_device_command_output.h"

#include <stdio.h>

static const char *safe_text(const char *text)
{
    return text != NULL ? text : "-";
}

static const char *digest_text(const uint8_t digest[32], char text[65])
{
    static const char hex[] = "0123456789abcdef";
    bool present = false;
    for(unsigned i = 0; i < 32U; ++i) {
        present = present || digest[i] != 0U;
        text[i * 2U] = hex[digest[i] >> 4]; text[i * 2U + 1U] = hex[digest[i] & 15U];
    }
    text[64] = '\0';
    return present ? text : "-";
}

static const char *resource_phase(sv_ui_asset_metadata_state_t state,
                                 sv_ui_asset_metadata_phase_t phase)
{
    if(state == SV_UI_ASSET_METADATA_NONE) return "none";
    if(state != SV_UI_ASSET_METADATA_VALID) return "corrupt";
    switch(phase) {
        case SV_UI_ASSET_PHASE_STAGING: return "staging";
        case SV_UI_ASSET_PHASE_ASSETS_VERIFIED: return "assets_verified";
        case SV_UI_ASSET_PHASE_APP_PREPARED: return "app_prepared";
        case SV_UI_ASSET_PHASE_ABORTED: return "aborted";
        default: return "corrupt";
    }
}

static void device_command_emit(const slashvibe_device_command_io_t *io,
                                void *user_ctx,
                                const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_device_command_emit_id(const slashvibe_device_command_io_t *io,
                                      void *user_ctx,
                                      const slashvibe_device_command_status_t *status)
{
    char line[768];
    snprintf(line,
             sizeof(line),
             "SVDBG:ID mode=%s diag=%s board=%s main_lcd=%s small_lcd=%s usb=%04x:%04x usb_product=%s usb_serial=%s usb_audio=%s audio_diag=%s speaker=%s pogo=%s app=%s version=%s elf_sha256=%s built=%s %s selected_app=%s",
             safe_text(status->fw_mode),
             safe_text(status->diag_protocol),
             safe_text(status->board_profile),
             safe_text(status->main_lcd_profile),
             safe_text(status->small_lcd_state),
             (unsigned)status->usb_vid,
             (unsigned)status->usb_pid,
             safe_text(status->usb_product),
             safe_text(status->usb_serial),
             safe_text(status->usb_audio_state),
             safe_text(status->audio_diag_state),
             safe_text(status->speaker_backend),
             safe_text(status->pogo_state),
             safe_text(status->app_name),
             safe_text(status->app_version),
             status->app_elf_sha256[0] != '\0' ? status->app_elf_sha256 : "-",
             safe_text(status->app_date),
             safe_text(status->app_time),
             safe_text(status->selected_app));
    device_command_emit(io, user_ctx, line);
}

void slashvibe_device_command_emit_status(sv_device_query_t query,
                                          const slashvibe_device_command_io_t *io,
                                          void *user_ctx,
                                          const slashvibe_device_command_status_t *status)
{
    char line[768];
    switch(query) {
    case SV_DEVICE_QUERY_STATUS: {
        snprintf(line,
                 sizeof(line),
                 "SVDBG:STATUS usj=0 tinyusb=%d mounted=%d cdc=%d uptime_ms=%lu reset=%s(%d) stage=%s display=%s(%lu) ota_active=%d",
                 status->tinyusb_installed ? 1 : 0,
                 status->mounted ? 1 : 0,
                 status->cdc_connected ? 1 : 0,
                 (unsigned long)status->uptime_ms,
                 safe_text(status->reset_name),
                 status->reset_reason,
                 safe_text(status->stage),
                 safe_text(status->display_phase_name),
                 (unsigned long)status->display_phase,
                 status->ota_active ? 1 : 0);
        device_command_emit(io, user_ctx, line);
        break;
    }
    case SV_DEVICE_QUERY_OTA: {
        char asset_sha[65], bundle[65], app_sha[65];
        snprintf(line, sizeof(line),
                 "SVDBG:UI_ASSETS partition=%s size=%lu sha256=%s schema=%lu pack_version=%s ready=%d verified=%d bundle=%s",
                 status->ui_assets.partition[0] ? status->ui_assets.partition : "-",
                 (unsigned long)status->ui_assets.size,
                 digest_text(status->ui_assets.sha256, asset_sha),
                 (unsigned long)status->ui_assets.schema,
                 status->ui_assets.pack_version[0] ? status->ui_assets.pack_version : "-",
                 status->ui_assets.ready ? 1 : 0, status->ui_assets.verified ? 1 : 0,
                 digest_text(status->ui_assets.bundle_id, bundle));
        device_command_emit(io, user_ctx, line);
        for(unsigned slot = 0U; slot < 2U; ++slot) {
            const sv_ui_asset_metadata_record_t *record = &status->ui_metadata[slot];
            const bool valid = status->ui_metadata_state[slot] == SV_UI_ASSET_METADATA_VALID;
            snprintf(line, sizeof(line),
                     "SVDBG:UI_OTA slot=ota_%u phase=%s bundle=%s app_sha256=%s asset_sha256=%s asset_size=%lu",
                     slot, resource_phase(status->ui_metadata_state[slot], record->phase),
                     valid ? digest_text(record->bundle_id, bundle) : "-",
                     valid ? digest_text(record->app_sha256, app_sha) : "-",
                     valid ? digest_text(record->asset_sha256, asset_sha) : "-",
                     valid ? (unsigned long)record->asset_size : 0UL);
            device_command_emit(io, user_ctx, line);
        }
        snprintf(line,
                 sizeof(line),
                 "SVDBG:OTA_HEALTH state=%s pending_verify=%d monitor=%d recovered=%d notice_pending=%d last_invalid=%s ota_active=%d",
                 safe_text(status->ota_running_state),
                 status->ota_pending_verify ? 1 : 0,
                 status->ota_health_monitor_started ? 1 : 0,
                 status->ota_recovery_detected ? 1 : 0,
                 status->ota_recovery_notice_pending ? 1 : 0,
                 safe_text(status->ota_last_invalid_partition), status->ota_active ? 1 : 0);
        device_command_emit(io, user_ctx, line);
        snprintf(line,
                 sizeof(line),
                 "SVDBG:PART running=%s@0x%lx configured=%s@0x%lx next=%s@0x%lx",
                 safe_text(status->running_partition_label),
                 (unsigned long)status->running_partition_address,
                 safe_text(status->configured_partition_label),
                 (unsigned long)status->configured_partition_address,
                 safe_text(status->next_partition_label),
                 (unsigned long)status->next_partition_address);
        device_command_emit(io, user_ctx, line);
        break;
    }
    case SV_DEVICE_QUERY_HEAP: {
        snprintf(line,
                 sizeof(line),
                 "SVDBG:HEAP free=%lu internal=%lu minimum=%lu internal_largest=%lu internal_minimum=%lu psram=%lu psram_largest=%lu psram_minimum=%lu",
                 (unsigned long)status->heap_free,
                 (unsigned long)status->heap_internal,
                 (unsigned long)status->heap_minimum,
                 (unsigned long)status->heap_internal_largest,
                 (unsigned long)status->heap_internal_minimum,
                 (unsigned long)status->heap_psram,
                 (unsigned long)status->heap_psram_largest,
                 (unsigned long)status->heap_psram_minimum);
        device_command_emit(io, user_ctx, line);
        break;
    }
    case SV_DEVICE_QUERY_AUDIO: {
        snprintf(line,
                 sizeof(line),
                 "SVDBG:MIC started=%d runtime_ready=%d control_start=%d audio_start=%d input_generation=%lu audio_revision=%lu audio_generation=%lu audio_active=%d audio_consumer=%u uac_streaming=%d buffered_samples=%lu uart_rx=%lu uart_bytes=%lu uart_read_errors=%lu uart_partial=%lu uart_stack_low_water=%lu i2s_stack_low_water=%lu uart_frame_errors=%lu uart_errs=%lu/%lu/%lu/%lu/%lu/%lu/%lu/%lu control_errors=%lu status_rx=%lu last_uart_activity_ms=%lu sequence_gaps=%lu event_overflow=%lu i2s_frames=%lu i2s_timeouts=%lu i2s_errors=%lu pool_exhaust=%lu ready_overflow=%lu preroll_evictions=%lu consumer_conflicts=%lu underflows=%lu discontinuities=%lu",
                 status->mic_started ? 1 : 0,
                 status->mic_session_ready ? 1 : 0,
                 status->mic_control_start_result,
                 status->mic_audio_start_result,
                 (unsigned long)status->mic_connection_epoch,
                 (unsigned long)status->mic_route_revision,
                 (unsigned long)status->mic_route_generation,
                 status->mic_route_running ? 1 : 0,
                 (unsigned)status->mic_audio_consumer,
                 status->usb_audio_streaming ? 1 : 0,
                 (unsigned long)status->mic_buffered_samples,
                 (unsigned long)status->mic_uart_rx_records,
                 (unsigned long)status->mic_uart_rx_bytes,
                 (unsigned long)status->mic_uart_read_errors,
                 (unsigned long)status->mic_uart_partial_record_bytes,
                 (unsigned long)status->mic_uart_stack_low_water_bytes,
                 (unsigned long)status->mic_i2s_stack_low_water_bytes,
                 (unsigned long)status->mic_uart_frame_errors,
                 (unsigned long)status->mic_uart_cobs_errors,
                 (unsigned long)status->mic_uart_oversize_records,
                 (unsigned long)status->mic_uart_short_records,
                 (unsigned long)status->mic_uart_version_errors,
                 (unsigned long)status->mic_uart_channel_errors,
                 (unsigned long)status->mic_uart_sequence_errors,
                 (unsigned long)status->mic_uart_length_errors,
                 (unsigned long)status->mic_uart_crc_errors,
                 (unsigned long)status->mic_control_payload_errors,
                 (unsigned long)status->mic_status_records,
                 (unsigned long)status->mic_last_uart_activity_ms,
                 (unsigned long)status->mic_sequence_gaps,
                 (unsigned long)status->mic_control_event_overflows,
                 (unsigned long)status->mic_i2s_frames,
                 (unsigned long)status->mic_i2s_timeouts,
                 (unsigned long)status->mic_i2s_read_errors,
                 (unsigned long)status->mic_audio_pool_exhaustions,
                 (unsigned long)status->mic_audio_ready_overflows,
                 (unsigned long)status->mic_audio_preroll_evictions,
                 (unsigned long)status->mic_audio_consumer_conflicts,
                 (unsigned long)status->mic_uac_underflows,
                 (unsigned long)status->mic_uac_discontinuities);
        device_command_emit(io, user_ctx, line);
        snprintf(line, sizeof(line),
                 "SVDBG:MIC_PCM rate=%lu slot_samples=%lu left_nz=%lu right_nz=%lu left_peak=%lu right_peak=%lu pcm_samples=%lu pcm_nz=%lu pcm_peak=%lu",
                 (unsigned long)status->mic_i2s_input_rate,
                 (unsigned long)status->mic_raw_slot_samples,
                 (unsigned long)status->mic_raw_left_nonzero,
                 (unsigned long)status->mic_raw_right_nonzero,
                 (unsigned long)status->mic_raw_left_peak,
                 (unsigned long)status->mic_raw_right_peak,
                 (unsigned long)status->mic_pcm_samples,
                 (unsigned long)status->mic_pcm_nonzero,
                 (unsigned long)status->mic_pcm_peak);
        device_command_emit(io, user_ctx, line);
        snprintf(line, sizeof(line),
                 "SVDBG:MIC_SPEAKER ready=%lu frames=%lu dropped=%lu write_errors=%lu last_error=%lu uac_usb_bytes=%lu uac_fifo_need_peak=%lu uac_fb_packets=%lu uac_fb_value=%lu uac_rx=%lu uac_written=%lu uac_peak=%lu uac_errors=%lu uac_last_error=%lu"
                 " uac_full_batches=%lu uac_short_batches=%lu uac_retries=%lu uac_recovered=%lu uac_max_refill_gap_us=%lu uac_tx_queue_overflows=%lu timeout_stage=%lu timeout_requested=%lu timeout_written=%lu timeout_lock_us=%lu timeout_elapsed_us=%lu timeout_dma_waits=%lu timeout_dma_completions=%lu",
                 (unsigned long)status->speaker_ready,
                 (unsigned long)status->speaker_frames,
                 (unsigned long)status->speaker_dropped,
                 (unsigned long)status->speaker_write_errors,
                 (unsigned long)status->speaker_last_error,
                 (unsigned long)status->uac_speaker_usb_bytes,
                 (unsigned long)status->uac_speaker_fifo_need_peak,
                 (unsigned long)status->uac_speaker_feedback_packets,
                 (unsigned long)status->uac_speaker_feedback_value,
                 (unsigned long)status->uac_speaker_received,
                 (unsigned long)status->uac_speaker_written,
                 (unsigned long)status->uac_speaker_peak,
                 (unsigned long)status->uac_speaker_errors,
                 (unsigned long)status->uac_speaker_last_error,
                 (unsigned long)status->uac_full_batches,
                 (unsigned long)status->uac_short_batches,
                 (unsigned long)status->uac_retries,
                 (unsigned long)status->uac_recovered,
                 (unsigned long)status->uac_max_refill_gap_us,
                 (unsigned long)status->uac_tx_queue_overflows,
                 (unsigned long)status->uac_timeout_stage,
                 (unsigned long)status->uac_timeout_requested,
                 (unsigned long)status->uac_timeout_written,
                 (unsigned long)status->uac_timeout_lock_us,
                 (unsigned long)status->uac_timeout_elapsed_us,
                 (unsigned long)status->uac_timeout_dma_waits,
                 (unsigned long)status->uac_timeout_dma_completions);
        device_command_emit(io, user_ctx, line);
        break;
    }
    case SV_DEVICE_QUERY_DISPLAY: {
        snprintf(line,
                 sizeof(line),
                 "SVDBG:DISPLAY phase=%s(%lu) anim_paused=%d ota_active=%d ota_finished=%d ota_written=%lu ota_expected=%lu ota_partition=%s page=%s(%u) focus=%u count=%u scroll_y=%ld fps_overlay=%s fps=%lu.%lu low=%lu.%lu avg_ms=%lu.%lu max_ms=%lu.%lu jpeg_received=%lu jpeg_decoded=%lu jpeg_submitted=%lu jpeg_busy_drops=%lu jpeg_decode_errors=%lu stream_enter=%s stream_enter_error=%d",
                 safe_text(status->display_phase_name),
                 (unsigned long)status->display_phase,
                 status->display_animation_paused ? 1 : 0,
                 status->ota_active ? 1 : 0,
                 status->ota_finished ? 1 : 0,
                 (unsigned long)status->ota_written,
                 (unsigned long)status->ota_expected_size,
                 safe_text(status->ota_partition),
                 safe_text(status->ui_page_name),
                 (unsigned)status->ui_page,
                 (unsigned)status->ui_focus,
                 (unsigned)status->ui_count,
                 (long)status->ui_scroll_y,
                 status->perf_overlay_enabled ? "on" : "off",
                 (unsigned long)(status->perf_fps10 / 10U),
                 (unsigned long)(status->perf_fps10 % 10U),
                 (unsigned long)(status->perf_low10 / 10U),
                 (unsigned long)(status->perf_low10 % 10U),
                 (unsigned long)(status->perf_avg_ms10 / 10U),
                 (unsigned long)(status->perf_avg_ms10 % 10U),
                 (unsigned long)(status->perf_max_ms10 / 10U),
                 (unsigned long)(status->perf_max_ms10 % 10U),
                 (unsigned long)status->jpeg_received,
                 (unsigned long)status->jpeg_decoded,
                 (unsigned long)status->jpeg_submitted,
                 (unsigned long)status->jpeg_busy_drops,
                 (unsigned long)status->jpeg_decode_errors,
                 safe_text(status->jpeg_enter_step), status->jpeg_enter_error);
        device_command_emit(io, user_ctx, line);
        break;
    }
    case SV_DEVICE_QUERY_SETTINGS: {
        if(status->settings_query_result != ESP_OK) {
            snprintf(line, sizeof(line), "SVDBG:SETTINGS error=%s", esp_err_to_name(status->settings_query_result));
        } else {
            snprintf(line, sizeof(line), "SVDBG:SETTINGS revision=%lu persistence=%s load_errors=%lu save_errors=%lu",
                     (unsigned long)status->settings_revision, status->settings_persistence,
                     (unsigned long)status->settings_load_errors, (unsigned long)status->settings_save_errors);
        }
        device_command_emit(io, user_ctx, line);
        break;
    }
    case SV_DEVICE_QUERY_POGO: {
        snprintf(line,
                 sizeof(line),
                 "SVDBG:POGO supported=%d initialized=%d en_gpio=%d fault_gpio=%d output=%d fault_active=%d fault_latched=%d",
                 status->pogo_supported ? 1 : 0,
                 status->pogo_initialized ? 1 : 0,
                 status->pogo_en_gpio,
                 status->pogo_fault_gpio,
                 status->pogo_output_enabled ? 1 : 0,
                 status->pogo_fault_active ? 1 : 0,
                 status->pogo_fault_latched ? 1 : 0);
        device_command_emit(io, user_ctx, line);
        break;
    }
    default:
        break;
    }
}

void slashvibe_device_command_emit_health(const slashvibe_device_command_io_t *io,
                                          void *user_ctx,
                                          const slashvibe_device_command_status_t *status)
{
    char line[768];
    snprintf(line,
             sizeof(line),
             "SVDBG:HEALTH mode=%s board=%s main_lcd=%s usb=%04x:%04x diag=1 ota=1 tinyusb=%d cdc=%d small_lcd=%s lcd_started=%d main_display_started=%d small_lcd_started=%d usb_audio=%s audio_diag=%s speaker=%s pogo=%s stage=%s display=%s ota_active=%d page=%s fps=%lu.%lu",
             safe_text(status->fw_mode),
             safe_text(status->board_profile),
             safe_text(status->main_lcd_profile),
             (unsigned)status->usb_vid,
             (unsigned)status->usb_pid,
             status->tinyusb_installed ? 1 : 0,
             status->cdc_connected ? 1 : 0,
             safe_text(status->small_lcd_state),
             status->main_display_started ? 1 : 0,
             status->main_display_started ? 1 : 0,
             status->small_lcd_started ? 1 : 0,
             safe_text(status->usb_audio_state),
             safe_text(status->audio_diag_state),
             safe_text(status->speaker_backend),
             safe_text(status->pogo_state),
             safe_text(status->stage),
             safe_text(status->display_phase_name),
             status->ota_active ? 1 : 0,
             safe_text(status->ui_page_name),
             (unsigned long)(status->perf_fps10 / 10U),
             (unsigned long)(status->perf_fps10 % 10U));
    device_command_emit(io, user_ctx, line);
}

esp_err_t slashvibe_device_command_emit_unknown(const slashvibe_device_command_io_t *io,
                                                void *user_ctx,
                                                const char *cmd)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN DEVICE %s", cmd);
    device_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
