#include "sv_debug_usb.h"
#include "maintenance/adapters/usb_debug_main_lcd_adapters.h"

#include <stdio.h>

#include "main_lcd_debug.h"
#include "slashvibe_settings_service.h"
#include "slashvibe_settings_brightness.h"
#include "slashvibe_brightness_runtime.h"
#include "usb_device_diag.h"

static void usb_debug_main_lcd_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

static void usb_debug_main_lcd_format_status(char *buf, size_t buf_size, void *user_ctx)
{
    (void)user_ctx;
    char display_status[384];
    main_lcd_debug_format_status(display_status, sizeof(display_status));
    sv_settings_t committed = {0};
    (void)sv_settings_service_get(&committed);
    snprintf(buf, buf_size,
             "actual=%d committed=%u revision=%lu %s",
             sv_brightness_runtime_actual(),
             (unsigned)committed.brightness_percent,
             (unsigned long)committed.revision,
             display_status);
}

static void usb_debug_main_lcd_format_dsi_status(char *buf, size_t buf_size, void *user_ctx)
{
    (void)user_ctx;
    main_lcd_debug_format_dsi_status(buf, buf_size);
}

static esp_err_t usb_debug_main_lcd_backlight(bool enabled, void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_backlight_set(enabled);
}

static void usb_debug_main_lcd_brightness(
    int value,
    slashvibe_main_lcd_brightness_result_t *result,
    void *user_ctx)
{
    (void)user_ctx;
    if(result == NULL) return;
    sv_settings_t authoritative = {0};
    if(value < SV_SETTINGS_BRIGHTNESS_MIN_PERCENT ||
       value > SV_SETTINGS_BRIGHTNESS_MAX_PERCENT) {
        result->status = SV_SETTINGS_SYNC_INVALID_VALUE;
    } else if(!sv_settings_service_get(&authoritative)) {
        result->status = SV_SETTINGS_SYNC_BUSY;
    } else {
        sv_settings_t requested = authoritative;
        requested.brightness_percent = (uint8_t)value;
        result->status = sv_settings_service_apply(SV_SETTINGS_FIELD_BRIGHTNESS,
                                                   &requested,
                                                   &authoritative);
    }
    result->actual_percent = sv_brightness_runtime_actual();
    result->committed_percent = authoritative.brightness_percent;
    result->revision = authoritative.revision;
}

static esp_err_t usb_debug_main_lcd_reset(bool high, void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_reset_set(high);
}

static esp_err_t usb_debug_main_lcd_display_on(bool enabled, void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_display_on(enabled);
}

static esp_err_t usb_debug_main_lcd_kick(void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_kick();
}

static esp_err_t usb_debug_main_lcd_pattern(const char *value, void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_draw_pattern(value);
}

static esp_err_t usb_debug_main_lcd_self_test(bool enabled, void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_self_test(enabled);
}

static esp_err_t usb_debug_main_lcd_dpi(const char *value, void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_dpi_pattern(value);
}

static esp_err_t usb_debug_main_lcd_clock_lane(const char *value, void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_clock_lane_set(value);
}

const slashvibe_main_lcd_command_io_t usb_debug_main_lcd_io = {
    .emit = usb_debug_main_lcd_emit,
};

const slashvibe_main_lcd_command_ops_t usb_debug_main_lcd_ops = {
    .format_status = usb_debug_main_lcd_format_status,
    .format_dsi_status = usb_debug_main_lcd_format_dsi_status,
    .set_backlight = usb_debug_main_lcd_backlight,
    .set_brightness = usb_debug_main_lcd_brightness,
    .set_reset = usb_debug_main_lcd_reset,
    .set_display_on = usb_debug_main_lcd_display_on,
    .kick = usb_debug_main_lcd_kick,
    .draw_pattern = usb_debug_main_lcd_pattern,
    .set_self_test = usb_debug_main_lcd_self_test,
    .set_dpi_pattern = usb_debug_main_lcd_dpi,
    .set_clock_lane = usb_debug_main_lcd_clock_lane,
};
