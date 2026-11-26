#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "slashvibe_main_demo_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_main_demo_command_emit_start(
    const slashvibe_main_demo_command_io_t *io,
    void *user_ctx);
void slashvibe_main_demo_command_emit_stop(
    const slashvibe_main_demo_command_io_t *io,
    void *user_ctx);
void slashvibe_main_demo_command_emit_status(
    bool running,
    const slashvibe_main_demo_command_io_t *io,
    void *user_ctx);
void slashvibe_main_demo_command_emit_force(
    const slashvibe_main_demo_command_io_t *io,
    void *user_ctx);
esp_err_t slashvibe_main_demo_command_unknown(
    const char *arg,
    const slashvibe_main_demo_command_io_t *io,
    void *user_ctx);

#ifdef __cplusplus
}
#endif
