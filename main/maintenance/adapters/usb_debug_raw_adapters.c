#include "sv_debug_usb.h"
#include "maintenance/adapters/usb_debug_raw_adapters.h"

#include "main_lcd_debug.h"

static void usb_debug_raw_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

static esp_err_t usb_debug_raw_main_tx(uint8_t command,
                                       const uint8_t *data,
                                       size_t data_len,
                                       void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_tx_cmd(command, data, data_len);
}

static esp_err_t usb_debug_raw_main_rx(uint8_t command,
                                       uint8_t *data,
                                       size_t data_len,
                                       void *user_ctx)
{
    (void)user_ctx;
    return main_lcd_debug_rx_cmd(command, data, data_len);
}

static esp_err_t usb_debug_raw_lcd_tx(uint8_t command,
                                      const uint8_t *data,
                                      size_t data_len,
                                      void *user_ctx)
{
    (void)command;
    (void)data;
    (void)data_len;
    (void)user_ctx;
    return ESP_ERR_NOT_SUPPORTED;
}

const slashvibe_display_raw_command_io_t usb_debug_raw_display_io = {
    .emit = usb_debug_raw_emit,
};

const slashvibe_display_raw_command_ops_t usb_debug_raw_main_ops = {
    .tx = usb_debug_raw_main_tx,
    .rx = usb_debug_raw_main_rx,
};

const slashvibe_display_raw_command_ops_t usb_debug_raw_lcd_ops = {
    .tx = usb_debug_raw_lcd_tx,
};
