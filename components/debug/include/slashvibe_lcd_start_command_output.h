#pragma once

#include "esp_err.h"
#include "slashvibe_lcd_start_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_lcd_start_command_unknown(
    const char *arg,
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx);
void slashvibe_lcd_start_command_emit_already(
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx);
void slashvibe_lcd_start_command_emit_busy(
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx);
void slashvibe_lcd_start_command_emit_queued(
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx);
void slashvibe_lcd_start_command_emit_no_mem(
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx);
void slashvibe_lcd_start_command_emit_result(
    const slashvibe_lcd_start_command_io_t *io,
    void *user_ctx,
    esp_err_t ret);

#ifdef __cplusplus
}
#endif
