#include "sv_debug_usb.h"
#include "usb_cdc_runtime.h"
#include "maintenance/adapters/usb_debug_basic_adapters.h"

#include "esp_err.h"
#include "driver/gpio.h"
#include "soc/gpio_reg.h"
#include "soc/soc.h"

#include "sv_sound_feedback.h"
#include "slashvibe_boot_timeline.h"
#include "sv_debug_restart.h"
#include "slashvibe_hostlink.h"
#include "slashvibe_perf_tools.h"
#include "usb_device_status.h"
#include "bsp/usb_audio.h"
#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
#include "usb_device_uac.h"
#endif
#include "slashvibe_mic_control_runtime.h"

static void usb_debug_basic_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

static void usb_debug_basic_restart_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    (void)sv_debug_usb_reply_bound(line, usb_cdc_runtime_connection_generation(), 1000);
}

static bool usb_debug_basic_hostlink_capture_health(
    sv_hostlink_diagnostic_snapshot_t *out, uint32_t timeout_ms, void *user_ctx)
{
    (void)user_ctx;
    return slashvibe_hostlink_capture_diagnostics(out, timeout_ms);
}

static void usb_debug_basic_boot_get_status(slashvibe_boot_command_status_t *status,
                                            void *user_ctx)
{
    (void)user_ctx;
    if(status == NULL) {
        return;
    }

    status->strap = REG_READ(GPIO_STRAP_REG);
    status->gpio35 = gpio_get_level(GPIO_NUM_35);
    status->gpio36 = gpio_get_level(GPIO_NUM_36);
    status->gpio37 = gpio_get_level(GPIO_NUM_37);
    status->gpio38 = gpio_get_level(GPIO_NUM_38);
}

static void usb_debug_basic_boot_replay_timeline(void *user_ctx)
{
    (void)user_ctx;
    sv_boot_timeline_report();
}

static esp_err_t usb_debug_basic_beep_play(void *user_ctx)
{
    (void)user_ctx;
#if CONFIG_SLASHVIBE_AUDIO_DIAG_ENABLE
    return board_audio_diag_play_async(BOARD_AUDIO_DIAG_LCD_BEGIN) ? ESP_OK : ESP_ERR_INVALID_STATE;
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

static bool read_uac(sv_uac_diagnostics_t *out)
{
    slashvibe_mic_control_runtime_stats_t stats = {0};
    slashvibe_mic_control_runtime_get_stats(&stats);
    *out = (sv_uac_diagnostics_t){
        .frames = stats.i2s_frames, .underflows = stats.uac_underflows,
        .discontinuities = stats.uac_discontinuities, .streaming = usb_audio_runtime_is_active(),
        .i2s_rx_queue_overflows = stats.i2s_rx_queue_overflows,
        .mic_zero_samples = stats.uac_zero_samples,
    };
#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
    const uac_mic_transfer_stats_t mic = uac_device_mic_transfer_stats();
    out->mic_queued_empty = mic.queued_empty;
    out->mic_rejected = mic.rejected;
    out->mic_complete_empty = mic.complete_empty;
    out->mic_failed = mic.failed;
    out->mic_data_packets = mic.data_packets;
    out->mic_muted = uac_device_mic_muted();
    out->mic_short_reads = mic.short_reads;
    const uac_spk_transfer_stats_t spk = uac_device_spk_transfer_stats();
    out->spk_failed = spk.failed;
    out->spk_empty = spk.empty;
    out->spk_rearm_failed = spk.rearm_failed;
    out->spk_overwritten_frames = spk.overwritten_frames;
    out->spk_expand = spk.expanded;
    out->spk_shrink = spk.compressed;
#endif
    return true;
}

const slashvibe_hostlink_command_io_t usb_debug_basic_hostlink_io = {
    .emit = usb_debug_basic_emit,
    .format_pipeline_extension = sv_perf_format_refresh_probe,
};

const slashvibe_hostlink_command_ops_t usb_debug_basic_hostlink_ops = {
    .capture_health = usb_debug_basic_hostlink_capture_health,
    .read_runtime_stats = slashvibe_hostlink_get_runtime_stats,
    .read_device_status = slashvibe_hostlink_read_device_status,
    .read_uac = read_uac,
};

const slashvibe_device_command_io_t usb_debug_basic_device_io = {
    .emit = usb_debug_basic_emit,
};

const slashvibe_device_command_ops_t usb_debug_basic_device_ops = {
    .get_status = usb_device_status_get,
};

const slashvibe_boot_command_io_t usb_debug_basic_boot_io = {
    .emit = usb_debug_basic_emit,
};

const slashvibe_boot_command_ops_t usb_debug_basic_boot_ops = {
    .get_status = usb_debug_basic_boot_get_status,
    .replay_timeline = usb_debug_basic_boot_replay_timeline,
};

const slashvibe_beep_command_io_t usb_debug_basic_beep_io = {
    .emit = usb_debug_basic_emit,
};

const slashvibe_beep_command_ops_t usb_debug_basic_beep_ops = {
    .play = usb_debug_basic_beep_play,
};

const slashvibe_help_command_io_t usb_debug_basic_help_io = {
    .emit = usb_debug_basic_emit,
};

const slashvibe_restart_command_io_t usb_debug_basic_restart_io = {
    .emit = usb_debug_basic_restart_emit,
};

const slashvibe_restart_command_ops_t usb_debug_basic_restart_ops = {
    .request_restart = sv_debug_restart_request,
};
