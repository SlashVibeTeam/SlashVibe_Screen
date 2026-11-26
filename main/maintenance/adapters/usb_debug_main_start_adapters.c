#include "sv_debug_usb.h"
#include "maintenance/adapters/usb_debug_main_start_adapters.h"

#include "usb_device_diag.h"
#include "usb_device_state.h"
#include "usb_lcd_start_runtime.h"

static void usb_debug_main_start_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

static bool usb_debug_main_display_active(void *user_ctx)
{
    (void)user_ctx;
    return usb_device_state_is_main_display_started();
}

static bool usb_debug_main_start_busy(void *user_ctx)
{
    (void)user_ctx;
    return usb_lcd_start_runtime_is_main_busy();
}

static esp_err_t usb_debug_main_queue_start(const char *profile, void *user_ctx)
{
    (void)user_ctx;
    return usb_lcd_start_runtime_queue_main(profile);
}

const slashvibe_main_start_command_io_t usb_debug_main_start_io = {
    .emit = usb_debug_main_start_emit,
};

const slashvibe_main_start_command_ops_t usb_debug_main_start_ops = {
    .display_active = usb_debug_main_display_active,
    .start_busy = usb_debug_main_start_busy,
    .queue_start = usb_debug_main_queue_start,
};
