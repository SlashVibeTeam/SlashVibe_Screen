#pragma once

#include "esp_err.h"
#include "slashvibe_main_video_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_main_video_command_unknown(
    const char *arg,
    const slashvibe_main_video_command_io_t *io,
    void *user_ctx);
esp_err_t slashvibe_main_video_command_emit_ret(
    const char *name,
    const char *value,
    esp_err_t ret,
    const slashvibe_main_video_command_io_t *io,
    void *user_ctx);

#ifdef __cplusplus
}
#endif
