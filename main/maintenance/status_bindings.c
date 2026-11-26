#include "status_bindings.h"
#include "sv_streaming.h"
#include "usb_device_status.h"
#include "board_profile.h"
#include "slashvibe_perf_tools.h"
#include "slashvibe_aw_speaker_playback.h"
#include "display_lifecycle.h"
#include "small_spi_lcd.h"
#include "bsp/usb_audio.h"
#include "bsp/usb_device.h"
#include "usb_device_state.h"
#include "usb_mic_input.h"

static void identity(slashvibe_device_command_status_t *status)
{
    status->fw_mode = SLASHVIBE_FW_MODE;
    status->board_profile = SLASHVIBE_BOARD_PROFILE_NAME;
    status->main_lcd_profile = SLASHVIBE_MAIN_LCD_PROFILE_NAME;
    status->small_lcd_state = SLASHVIBE_SMALL_LCD_STATE;
    status->usb_audio_state = SLASHVIBE_USB_AUDIO_STATE;
    status->audio_diag_state = SLASHVIBE_AUDIO_DIAG_STATE;
    status->speaker_backend = SLASHVIBE_SPEAKER_BACKEND_NAME;
    status->usb_product = SLASHVIBE_USB_PRODUCT_NAME;
    status->usb_serial = bsp_usb_device_serial();
    status->usb_vid = (uint16_t)SLASHVIBE_USB_VID_VALUE;
    status->usb_pid = (uint16_t)SLASHVIBE_USB_PID_VALUE;
    status->selected_app = SV_SELECTED_APP_NAME;
}

static void runtime(sv_device_query_t query, slashvibe_device_command_status_t *status)
{
    if(query == SV_DEVICE_QUERY_AUDIO) {
        status->usb_audio_streaming = usb_audio_runtime_is_streaming();
        slashvibe_aw_speaker_stats_t speaker;
        slashvibe_aw_speaker_playback_get_stats(&speaker);
        status->speaker_ready = speaker.ready;
        status->speaker_frames = speaker.frames;
        status->speaker_dropped = speaker.dropped;
        status->speaker_write_errors = speaker.write_errors;
        status->speaker_last_error = speaker.last_error;
        sv_uac_speaker_stats_t uac;
        sv_uac_speaker_read_stats(&uac);
        status->uac_speaker_usb_bytes = uac.usb_bytes;
        status->uac_speaker_fifo_need_peak = uac.fifo_need_peak;
        status->uac_speaker_feedback_packets = uac.feedback_packets;
        status->uac_speaker_feedback_value = uac.feedback_value;
        status->uac_speaker_received = uac.received_frames;
        status->uac_speaker_written = uac.written_frames;
        status->uac_speaker_peak = uac.peak;
        status->uac_speaker_errors = uac.errors;
        status->uac_speaker_last_error = uac.last_error;
        status->uac_full_batches = uac.full_batches;
        status->uac_short_batches = uac.short_batches;
        status->uac_retries = uac.retries;
        status->uac_recovered = uac.recovered;
        status->uac_max_refill_gap_us = uac.max_refill_gap_us;
        status->uac_tx_queue_overflows = uac.tx_queue_overflows;
        status->uac_timeout_stage = uac.timeout_stage;
        status->uac_timeout_requested = uac.timeout_requested;
        status->uac_timeout_written = uac.timeout_written;
        status->uac_timeout_lock_us = uac.timeout_lock_us;
        status->uac_timeout_elapsed_us = uac.timeout_elapsed_us;
        status->uac_timeout_dma_waits = uac.timeout_dma_waits;
        status->uac_timeout_dma_completions = uac.timeout_dma_completions;
        return;
    }
    const display_lifecycle_phase_t phase = display_lifecycle_phase();
    status->display_phase_name = display_lifecycle_phase_name(phase);
    status->display_phase = (uint32_t)phase;
    if(query == SV_DEVICE_QUERY_STATUS) return;
    sv_perf_overlay_status_t perf;
    sv_perf_overlay_get_status(&perf);
    status->perf_fps10 = perf.fps10;
    status->main_display_started = usb_device_state_is_main_display_started();
    status->small_lcd_started = small_spi_lcd_is_started();
    if(query == SV_DEVICE_QUERY_HEALTH) return;
    const sv_streaming_stats_t streaming = sv_streaming_get_stats();
    status->jpeg_received = streaming.received;
    status->jpeg_decoded = streaming.decoded;
    status->jpeg_submitted = streaming.submitted;
    status->jpeg_busy_drops = streaming.busy_drops;
    status->jpeg_decode_errors = streaming.decode_errors;
    status->jpeg_enter_step = streaming.last_enter_step;
    status->jpeg_enter_error = streaming.last_enter_error;
    status->display_animation_paused = display_lifecycle_animation_paused();
    status->perf_overlay_enabled = perf.overlay_enabled;
    status->perf_low10 = perf.low10;
    status->perf_avg_ms10 = perf.avg_ms10;
    status->perf_max_ms10 = perf.max_ms10;
}

esp_err_t sv_device_status_bindings_start(void)
{
    const sv_device_status_platform_t platform = {.identity = identity, .runtime = runtime};
    return sv_device_status_configure(&platform);
}
