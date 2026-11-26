#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_fade_command_emit_cb_t)(const char *line, void *user_ctx);
typedef esp_err_t (*slashvibe_fade_command_start_cb_t)(void *user_ctx);
typedef esp_err_t (*slashvibe_fade_command_bool_cb_t)(bool enabled, void *user_ctx);
typedef void (*slashvibe_fade_command_status_cb_t)(char *buf, size_t buf_size, void *user_ctx);

typedef struct {
    slashvibe_fade_command_emit_cb_t emit;
} slashvibe_fade_command_io_t;

typedef struct {
    slashvibe_fade_command_start_cb_t start_lvgl;
    slashvibe_fade_command_start_cb_t start_fast;
    slashvibe_fade_command_start_cb_t start_ppa;
    slashvibe_fade_command_bool_cb_t set_snapshot_enabled;
    slashvibe_fade_command_status_cb_t format_status;
} slashvibe_fade_command_ops_t;

esp_err_t slashvibe_fade_command_handle(const char *arg,
                                        const slashvibe_fade_command_io_t *io,
                                        const slashvibe_fade_command_ops_t *ops,
                                        void *user_ctx);

#ifdef __cplusplus
}
#endif
