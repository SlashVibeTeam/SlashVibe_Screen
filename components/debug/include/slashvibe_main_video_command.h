#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_main_video_command_emit_cb_t)(const char *line, void *user_ctx);
typedef esp_err_t (*slashvibe_main_video_command_mode_cb_t)(const char *mode, void *user_ctx);
typedef esp_err_t (*slashvibe_main_video_command_bool_cb_t)(bool enabled, void *user_ctx);

typedef struct {
    slashvibe_main_video_command_emit_cb_t emit;
} slashvibe_main_video_command_io_t;

typedef struct {
    slashvibe_main_video_command_mode_cb_t set_video_mode;
    slashvibe_main_video_command_bool_cb_t set_stream;
} slashvibe_main_video_command_ops_t;

esp_err_t slashvibe_main_video_command_handle(const char *arg,
                                              const slashvibe_main_video_command_io_t *io,
                                              const slashvibe_main_video_command_ops_t *ops,
                                              void *user_ctx);

#ifdef __cplusplus
}
#endif
