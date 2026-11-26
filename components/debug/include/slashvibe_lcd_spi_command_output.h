#pragma once

#include <stdint.h>

#include "esp_err.h"
#include "slashvibe_lcd_spi_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_lcd_spi_command_emit_result(
    uint32_t hz,
    esp_err_t ret,
    const slashvibe_lcd_spi_command_io_t *io,
    void *user_ctx);
esp_err_t slashvibe_lcd_spi_command_unknown(
    const char *arg,
    const slashvibe_lcd_spi_command_io_t *io,
    void *user_ctx);

#ifdef __cplusplus
}
#endif
