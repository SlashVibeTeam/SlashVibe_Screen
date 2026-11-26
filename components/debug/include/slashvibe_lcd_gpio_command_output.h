#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "slashvibe_lcd_gpio_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_lcd_gpio_command_emit_result(
    const char *name,
    bool high,
    esp_err_t ret,
    const slashvibe_lcd_gpio_command_io_t *io,
    void *user_ctx);
esp_err_t slashvibe_lcd_gpio_command_unknown(
    const char *arg,
    const slashvibe_lcd_gpio_command_io_t *io,
    void *user_ctx);

#ifdef __cplusplus
}
#endif
