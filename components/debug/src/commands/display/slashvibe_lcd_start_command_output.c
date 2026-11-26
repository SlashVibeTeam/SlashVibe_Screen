#include "slashvibe_lcd_start_command_output.h"

#include <stdio.h>

static void lcd_start_command_emit(const slashvibe_lcd_start_command_io_t *io,
                                   void *user_ctx,
                                   const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

esp_err_t slashvibe_lcd_start_command_unknown(
    const char *arg,
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN LCD %s", arg);
    lcd_start_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}

void slashvibe_lcd_start_command_emit_already(
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx)
{
    lcd_start_command_emit(io, user_ctx, "SVDBG:LCD START ESP_OK already");
}

void slashvibe_lcd_start_command_emit_busy(
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx)
{
    lcd_start_command_emit(io, user_ctx, "SVDBG:LCD START ESP_ERR_INVALID_STATE busy");
}

void slashvibe_lcd_start_command_emit_queued(
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx)
{
    lcd_start_command_emit(io, user_ctx, "SVDBG:LCD START queued");
}

void slashvibe_lcd_start_command_emit_no_mem(
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx)
{
    lcd_start_command_emit(io, user_ctx, "SVDBG:LCD START ESP_ERR_NO_MEM");
}

void slashvibe_lcd_start_command_emit_result(
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx,
    esp_err_t ret)
{
    char line[160];
    snprintf(line, sizeof(line), "SVDBG:LCD START %s", esp_err_to_name(ret));
    lcd_start_command_emit(io, user_ctx, line);
}
