#pragma once

#include "esp_err.h"

#include "slashvibe_display_raw_command.h"
#include "slashvibe_lcd_gpio_command.h"
#include "slashvibe_lcd_runtime_command.h"
#include "slashvibe_lcd_spi_command.h"
#include "slashvibe_lcd_start_command.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const slashvibe_lcd_start_command_io_t *start;
    const slashvibe_lcd_gpio_command_io_t *gpio;
    const slashvibe_lcd_spi_command_io_t *spi;
    const slashvibe_display_raw_command_io_t *raw;
    const slashvibe_lcd_runtime_command_io_t *runtime;
} slashvibe_lcd_command_io_t;

typedef struct {
    const slashvibe_lcd_start_command_ops_t *start;
    const slashvibe_lcd_gpio_command_ops_t *gpio;
    const slashvibe_lcd_spi_command_ops_t *spi;
    const slashvibe_display_raw_command_ops_t *raw;
    const slashvibe_lcd_runtime_command_ops_t *runtime;
} slashvibe_lcd_command_ops_t;

esp_err_t slashvibe_lcd_command_handle(const char *arg,
                                       const slashvibe_lcd_command_io_t *io,
                                       const slashvibe_lcd_command_ops_t *ops,
                                       void *user_ctx);

#ifdef __cplusplus
}
#endif
