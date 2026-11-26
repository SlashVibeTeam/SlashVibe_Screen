#include "slashvibe_lcd_gpio_command_output.h"

#include <stdio.h>

static void lcd_gpio_command_emit(const slashvibe_lcd_gpio_command_io_t *io,
                                  void *user_ctx,
                                  const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_lcd_gpio_command_emit_result(
    const char *name,
    bool high,
    esp_err_t ret,
    const slashvibe_lcd_gpio_command_io_t *io,
    void *user_ctx)
{
    char line[96];
    snprintf(line,
             sizeof(line),
             "SVDBG:LCD %s %d %s",
             name,
             high ? 1 : 0,
             esp_err_to_name(ret));
    lcd_gpio_command_emit(io, user_ctx, line);
}

esp_err_t slashvibe_lcd_gpio_command_unknown(
    const char *arg,
    const slashvibe_lcd_gpio_command_io_t *io,
    void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN LCD %s", arg);
    lcd_gpio_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
