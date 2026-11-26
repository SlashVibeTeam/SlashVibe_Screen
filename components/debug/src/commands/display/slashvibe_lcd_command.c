#include "slashvibe_lcd_command.h"

#include <string.h>

esp_err_t slashvibe_lcd_command_handle(const char *arg,
                                       const slashvibe_lcd_command_io_t *io,
                                       const slashvibe_lcd_command_ops_t *ops,
                                       void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strcmp(arg, "START") == 0) {
        return slashvibe_lcd_start_command_handle(arg,
                                                  io != NULL ? io->start : NULL,
                                                  ops != NULL ? ops->start : NULL,
                                                  user_ctx);
    }
    if(strncmp(arg, "BL ", 3) == 0 || strncmp(arg, "RST ", 4) == 0) {
        return slashvibe_lcd_gpio_command_handle(arg,
                                                 io != NULL ? io->gpio : NULL,
                                                 ops != NULL ? ops->gpio : NULL,
                                                 user_ctx);
    }
    if(strncmp(arg, "SPIHZ ", 6) == 0) {
        return slashvibe_lcd_spi_command_handle(arg,
                                                io != NULL ? io->spi : NULL,
                                                ops != NULL ? ops->spi : NULL,
                                                user_ctx);
    }
    if(strncmp(arg, "RAW ", 4) == 0) {
        return slashvibe_display_raw_command_handle("LCD",
                                                    arg,
                                                    io != NULL ? io->raw : NULL,
                                                    ops != NULL ? ops->raw : NULL,
                                                    user_ctx);
    }

    return slashvibe_lcd_runtime_command_handle(arg,
                                                io != NULL ? io->runtime : NULL,
                                                ops != NULL ? ops->runtime : NULL,
                                                user_ctx);
}
