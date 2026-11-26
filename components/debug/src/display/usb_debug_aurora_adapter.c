#include "sv_debug_usb.h"
#include "usb_debug_aurora_adapter.h"

#if SLASHVIBE_AURORA_TEST
#include <stdint.h>
#include <stdio.h>

#include "esp_err.h"

#include "bsp/display.h"

#include "aurora.h"
#include "aurora_test_control.h"
#include "usb_device_diag.h"

static int32_t usb_debug_float_fixed_2(float value)
{
    return (int32_t)(value * 100.0f + (value >= 0.0f ? 0.5f : -0.5f));
}

static void usb_debug_format_fixed_2(char *buf, size_t buf_size, float value)
{
    int32_t fixed = usb_debug_float_fixed_2(value);
    const char *sign = "";
    if (fixed < 0) {
        sign = "-";
        fixed = -fixed;
    }
    snprintf(buf, buf_size, "%s%ld.%02ld",
             sign,
             (long)(fixed / 100),
             (long)(fixed % 100));
}

static void usb_debug_aurora_emit(const char *line, void *user_ctx);

static void usb_debug_aurora_print_status(void *user_ctx)
{
    (void)user_ctx;
    char amp[16];
    char speed[16];
    char bright[16];
    char hue[16];
    char env[16];
    char level[16];
    char fps[16];
    AuroraPerfStatus perf;
    AuroraSurfaceMode surface = aurora_get_surface_mode();

    usb_debug_format_fixed_2(amp, sizeof(amp), aurora_test_get_amplitude_scale());
    usb_debug_format_fixed_2(speed, sizeof(speed), aurora_get_speed());
    usb_debug_format_fixed_2(bright, sizeof(bright), aurora_get_brightness());
    usb_debug_format_fixed_2(hue, sizeof(hue), aurora_get_hue_shift());
    usb_debug_format_fixed_2(env, sizeof(env), aurora_get_audio_envelope());
    if (aurora_test_audio_level_override_enabled()) {
        usb_debug_format_fixed_2(level, sizeof(level), aurora_test_get_audio_level_override());
    } else {
        snprintf(level, sizeof(level), "auto");
    }
    aurora_get_perf_status(&perf);
    usb_debug_format_fixed_2(fps, sizeof(fps), (float)perf.fps_x100 / 100.0f);

    char output[512];
    int length = snprintf(output, sizeof(output), "SVDBG:AURORA STATUS preset=%d/%d name=%s layout=%d/%d name=%s surface=%d/%s amp=%s speed=%s bright=%s hue=%s audio=%d level=%s env=%s auto=%d wake=%d wake_amt=%u fps=%s frame_ms=%lu render_ms=%lu upscale_ms=%lu blit_ms=%lu blit=%s upret=%s upmode=%u ppa=%d skip=%d upd=%ux%u+%u+%u dummy=%d dsup=%d datt=%lu dret=%s dfb=%ux%u/%luB/%u display=%ux%u render=%ux%u",
                           aurora_get_preset(),
                           aurora_preset_count(),
                           aurora_preset_name(aurora_get_preset()),
                           aurora_get_layout(),
                           aurora_layout_count(),
                           aurora_layout_name(aurora_get_layout()),
                           (int)surface,
                           aurora_surface_mode_name(surface),
                           amp,
                           speed,
                           bright,
                           hue,
                           aurora_test_audio_enabled() ? 1 : 0,
                           level,
                           env,
                           aurora_test_auto_cycle_enabled() ? 1 : 0,
                           perf.wake_active ? 1 : 0,
                           (unsigned)perf.wake_amount,
                           fps,
                           (unsigned long)perf.frame_ms,
                           (unsigned long)perf.render_ms,
                           (unsigned long)perf.upscale_ms,
                           (unsigned long)perf.blit_ms,
                           esp_err_to_name(perf.blit_ret),
                           esp_err_to_name(perf.upscale_ret),
                           (unsigned)perf.upscale_mode,
                           perf.ppa_ready ? 1 : 0,
                           perf.skipped ? 1 : 0,
                           perf.update_w,
                           perf.update_h,
                           perf.update_x,
                           perf.update_y,
                           perf.dummy_draw ? 1 : 0,
                           perf.dummy_supported ? 1 : 0,
                           (unsigned long)perf.dummy_attempts,
                           esp_err_to_name(perf.dummy_start_ret),
                           perf.dummy_fb_w,
                           perf.dummy_fb_h,
                           (unsigned long)perf.dummy_fb_bytes,
                           perf.dummy_color_bytes,
                           perf.display_w,
                           perf.display_h,
                           perf.render_w,
                           perf.render_h);
    usb_debug_aurora_emit(length < 0 || (size_t)length >= sizeof(output) ?
        "SVDBG:ERR diagnostic line overflow" : output, user_ctx);
}

static esp_err_t usb_debug_aurora_lock(uint32_t timeout_ms, void *user_ctx)
{
    (void)user_ctx;
    return bsp_display_lock(timeout_ms);
}

static void usb_debug_aurora_unlock(void *user_ctx)
{
    (void)user_ctx;
    bsp_display_unlock();
}

static void usb_debug_aurora_emit(const char *line, void *user_ctx)
{
    const usb_debug_aurora_reply_t *reply = user_ctx;
    if(reply != NULL && reply->emit != NULL) reply->emit(line, reply->context);
    else sv_debug_usb_reply(line);
}

static int usb_debug_aurora_preset_count(void *user_ctx)
{
    (void)user_ctx;
    return aurora_preset_count();
}

static void usb_debug_aurora_preset_cycle(int dir, void *user_ctx)
{
    (void)user_ctx;
    aurora_cycle_preset(dir);
}

static void usb_debug_aurora_preset_set(int index, void *user_ctx)
{
    (void)user_ctx;
    aurora_set_preset(index);
}

static int usb_debug_aurora_layout_count(void *user_ctx)
{
    (void)user_ctx;
    return aurora_layout_count();
}

static void usb_debug_aurora_layout_cycle(int dir, void *user_ctx)
{
    (void)user_ctx;
    aurora_cycle_layout(dir);
}

static void usb_debug_aurora_layout_set(int index, void *user_ctx)
{
    (void)user_ctx;
    aurora_set_layout(index);
}

static void usb_debug_aurora_surface_set(slashvibe_aurora_command_surface_t surface, void *user_ctx)
{
    (void)user_ctx;
    aurora_set_surface_mode(surface == SLASHVIBE_AURORA_SURFACE_LIGHT ?
                            AURORA_SURFACE_LIGHT : AURORA_SURFACE_DARK);
}

static void usb_debug_aurora_auto_set(bool enabled, void *user_ctx)
{
    (void)user_ctx;
    aurora_test_set_auto_cycle(enabled);
}

static void usb_debug_aurora_wake_set(bool active, void *user_ctx)
{
    (void)user_ctx;
    aurora_test_set_wake_active(active);
}

static void usb_debug_aurora_amplitude_set(float value, void *user_ctx)
{
    (void)user_ctx;
    aurora_test_set_amplitude_scale(value);
}

static void usb_debug_aurora_speed_set(float value, void *user_ctx)
{
    (void)user_ctx;
    aurora_set_speed(value);
}

static void usb_debug_aurora_brightness_set(float value, void *user_ctx)
{
    (void)user_ctx;
    aurora_set_brightness(value);
}

static void usb_debug_aurora_hue_set(float value, void *user_ctx)
{
    (void)user_ctx;
    aurora_set_hue_shift(value);
}

static void usb_debug_aurora_audio_set(bool enabled, void *user_ctx)
{
    (void)user_ctx;
    aurora_test_set_audio_enabled(enabled);
}

static void usb_debug_aurora_level_auto(void *user_ctx)
{
    (void)user_ctx;
    aurora_test_set_audio_level_override(false, 0.0f);
    aurora_test_set_audio_enabled(true);
}

static void usb_debug_aurora_level_set(float value, void *user_ctx)
{
    (void)user_ctx;
    aurora_test_set_audio_level_override(true, value);
    aurora_test_set_audio_enabled(true);
}

static void usb_debug_aurora_reset(void *user_ctx)
{
    (void)user_ctx;
    aurora_set_preset(0);
    aurora_set_layout(2);
    aurora_test_set_amplitude_scale(1.0f);
    aurora_set_speed(1.0f);
    aurora_set_brightness(1.0f);
    aurora_set_surface_mode(AURORA_SURFACE_DARK);
    aurora_set_hue_shift(0.0f);
    aurora_test_set_audio_level_override(false, 0.0f);
    aurora_test_set_audio_enabled(true);
    aurora_test_set_wake_active(true);
    aurora_test_set_auto_cycle(true);
}

static void usb_debug_aurora_note_manual_control(void *user_ctx)
{
    (void)user_ctx;
    aurora_test_note_manual_control();
}

const slashvibe_aurora_command_io_t usb_debug_aurora_adapter_io = {
    .lock = usb_debug_aurora_lock,
    .unlock = usb_debug_aurora_unlock,
    .emit = usb_debug_aurora_emit,
};

const slashvibe_aurora_command_ops_t usb_debug_aurora_adapter_ops = {
    .status = usb_debug_aurora_print_status,
    .preset_count = usb_debug_aurora_preset_count,
    .preset_cycle = usb_debug_aurora_preset_cycle,
    .preset_set = usb_debug_aurora_preset_set,
    .layout_count = usb_debug_aurora_layout_count,
    .layout_cycle = usb_debug_aurora_layout_cycle,
    .layout_set = usb_debug_aurora_layout_set,
    .surface_set = usb_debug_aurora_surface_set,
    .auto_set = usb_debug_aurora_auto_set,
    .wake_set = usb_debug_aurora_wake_set,
    .amplitude_set = usb_debug_aurora_amplitude_set,
    .speed_set = usb_debug_aurora_speed_set,
    .brightness_set = usb_debug_aurora_brightness_set,
    .hue_set = usb_debug_aurora_hue_set,
    .audio_set = usb_debug_aurora_audio_set,
    .level_auto = usb_debug_aurora_level_auto,
    .level_set = usb_debug_aurora_level_set,
    .reset = usb_debug_aurora_reset,
    .note_manual_control = usb_debug_aurora_note_manual_control,
};
#endif
