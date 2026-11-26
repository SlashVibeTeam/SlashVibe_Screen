#include "slashvibe_lcd_runtime_command_output.h"

#include <stdio.h>

void slashvibe_lcd_runtime_command_emit(const slashvibe_lcd_runtime_command_io_t *io,
                                        void *user_ctx,
                                        const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

esp_err_t slashvibe_lcd_runtime_command_unknown(const char *arg,
                                                const slashvibe_lcd_runtime_command_io_t *io,
                                                void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN LCD %s", arg != NULL ? arg : "");
    slashvibe_lcd_runtime_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}

esp_err_t slashvibe_lcd_runtime_command_emit_ret(const char *name,
                                                 const char *value,
                                                 esp_err_t ret,
                                                 const slashvibe_lcd_runtime_command_io_t *io,
                                                 void *user_ctx)
{
    char line[256];
    if(value != NULL) {
        snprintf(line, sizeof(line), "SVDBG:LCD %s %s %s", name, value, esp_err_to_name(ret));
    } else {
        snprintf(line, sizeof(line), "SVDBG:LCD %s %s", name, esp_err_to_name(ret));
    }
    slashvibe_lcd_runtime_command_emit(io, user_ctx, line);
    return ESP_OK;
}

esp_err_t slashvibe_lcd_runtime_command_emit_pins(
    slashvibe_lcd_runtime_command_format_cb_t format,
    const slashvibe_lcd_runtime_command_io_t *io,
    void *user_ctx)
{
    if(format == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char pins[192];
    format(pins, sizeof(pins), user_ctx);

    char line[256];
    snprintf(line, sizeof(line), "SVDBG:LCD PINS %s", pins);
    slashvibe_lcd_runtime_command_emit(io, user_ctx, line);
    return ESP_OK;
}
