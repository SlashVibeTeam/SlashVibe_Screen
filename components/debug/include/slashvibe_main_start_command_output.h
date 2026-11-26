#pragma once

#include "esp_err.h"
#include "slashvibe_main_start_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_main_start_command_emit_display_active(
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx);
void slashvibe_main_start_command_emit_busy(
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx);
void slashvibe_main_start_command_emit_queued(
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx);
void slashvibe_main_start_command_emit_no_mem(
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx);
void slashvibe_main_start_command_emit_result(
    esp_err_t ret,
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx);
esp_err_t slashvibe_main_start_command_unknown(
    const char *arg,
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx);

#ifdef __cplusplus
}
#endif
