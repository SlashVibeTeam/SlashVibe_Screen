#include "sv_debug_usb.h"
#include "maintenance/adapters/usb_debug_main_video_adapters.h"

#include "main_lcd_debug.h"
#include "usb_device_diag.h"

static void usb_debug_main_video_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

static esp_err_t usb_debug_main_video_mode(const char *mode, void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_set_video_mode(mode);
}

static esp_err_t usb_debug_main_video_stream(bool enabled, void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_stream_set(enabled);
}

const slashvibe_main_video_command_io_t usb_debug_main_video_io = {
    .emit = usb_debug_main_video_emit,
};

const slashvibe_main_video_command_ops_t usb_debug_main_video_ops = {
    .set_video_mode = usb_debug_main_video_mode,
    .set_stream = usb_debug_main_video_stream,
};
