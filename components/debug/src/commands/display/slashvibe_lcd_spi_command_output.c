#include "slashvibe_lcd_spi_command_output.h"

#include <stdio.h>

static void lcd_spi_command_emit(const slashvibe_lcd_spi_command_io_t *io,
                                 void *user_ctx,
                                 const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_lcd_spi_command_emit_result(
    uint32_t hz,
    esp_err_t ret,
    const slashvibe_lcd_spi_command_io_t *io,
    void *user_ctx)
{
    char line[160];
    snprintf(line, sizeof(line), "SVDBG:LCD SPIHZ %lu %s", (unsigned long)hz, esp_err_to_name(ret));
    lcd_spi_command_emit(io, user_ctx, line);
}

esp_err_t slashvibe_lcd_spi_command_unknown(
    const char *arg,
    const slashvibe_lcd_spi_command_io_t *io,
    void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN LCD %s", arg);
    lcd_spi_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
