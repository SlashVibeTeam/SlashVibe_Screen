#include "sv_debug_usb.h"
#include "maintenance/adapters/usb_debug_lcd_adapters.h"

#include "small_spi_lcd.h"

static void usb_debug_lcd_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

/* V6 No auxiliary screen hardware. The parser still verifies the parameters and responds according to the format of existing commands. */
static esp_err_t unsupported_spi_hz(uint32_t hz, void *user_ctx)
{
    (void)hz;
    (void)user_ctx;
    return ESP_ERR_NOT_SUPPORTED;
}

static esp_err_t unsupported_switch(bool enabled, void *user_ctx)
{
    (void)enabled;
    (void)user_ctx;
    return ESP_ERR_NOT_SUPPORTED;
}

static esp_err_t unsupported_text(const char *value, void *user_ctx)
{
    (void)value;
    (void)user_ctx;
    return ESP_ERR_NOT_SUPPORTED;
}

static esp_err_t unsupported_action(void *user_ctx)
{
    (void)user_ctx;
    return ESP_ERR_NOT_SUPPORTED;
}

static void usb_debug_lcd_runtime_pins(char *buf, size_t buf_size, void *user_ctx)
{
    (void)user_ctx;
    small_spi_lcd_debug_format_pins(buf, buf_size);
}

const slashvibe_lcd_spi_command_io_t usb_debug_lcd_spi_io = {
    .emit = usb_debug_lcd_emit,
};

const slashvibe_lcd_spi_command_ops_t usb_debug_lcd_spi_ops = {
    .set_hz = unsupported_spi_hz,
};

const slashvibe_lcd_gpio_command_io_t usb_debug_lcd_gpio_io = {
    .emit = usb_debug_lcd_emit,
};

const slashvibe_lcd_gpio_command_ops_t usb_debug_lcd_gpio_ops = {
    .set_backlight = unsupported_switch,
    .set_reset = unsupported_switch,
};

const slashvibe_lcd_runtime_command_io_t usb_debug_lcd_runtime_io = {
    .emit = usb_debug_lcd_emit,
};

const slashvibe_lcd_runtime_command_ops_t usb_debug_lcd_runtime_ops = {
    .set_init_profile = unsupported_text,
    .signal_walk_start = unsupported_action,
    .signal_walk_stop = unsupported_action,
    .set_pattern = unsupported_text,
    .set_display_on = unsupported_switch,
    .set_invert = unsupported_switch,
    .kick = unsupported_action,
    .format_pins = usb_debug_lcd_runtime_pins,
};
