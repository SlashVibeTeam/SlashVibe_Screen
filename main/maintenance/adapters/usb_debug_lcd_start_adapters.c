#include "sv_debug_usb.h"
#include "maintenance/adapters/usb_debug_lcd_start_adapters.h"

#include "small_spi_lcd.h"
#include "usb_device_diag.h"
#include "usb_lcd_start_runtime.h"

static void usb_debug_lcd_start_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

static bool usb_debug_lcd_is_started(void *user_ctx)
{
    (void)user_ctx;
    return small_spi_lcd_is_started();
}

static bool usb_debug_lcd_start_busy(void *user_ctx)
{
    (void)user_ctx;
    return usb_lcd_start_runtime_is_small_busy();
}

static esp_err_t usb_debug_lcd_queue_start(void *user_ctx)
{
    (void)user_ctx;
    return usb_lcd_start_runtime_queue_small();
}

const slashvibe_lcd_start_command_io_t usb_debug_lcd_start_io = {
    .emit = usb_debug_lcd_start_emit,
};

const slashvibe_lcd_start_command_ops_t usb_debug_lcd_start_ops = {
    .is_started = usb_debug_lcd_is_started,
    .start_busy = usb_debug_lcd_start_busy,
    .queue_start = usb_debug_lcd_queue_start,
};
