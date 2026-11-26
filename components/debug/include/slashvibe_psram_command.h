#pragma once

#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_psram_command_emit_cb_t)(const char *line, void *user_ctx);
typedef void (*slashvibe_psram_command_stage_cb_t)(const char *stage, void *user_ctx);
typedef esp_err_t (*slashvibe_psram_command_init_cb_t)(void *user_ctx);
typedef void (*slashvibe_psram_command_status_cb_t)(char *buf, size_t buf_size, void *user_ctx);

typedef struct {
    slashvibe_psram_command_emit_cb_t emit;
    slashvibe_psram_command_stage_cb_t set_stage;
} slashvibe_psram_command_io_t;

typedef struct {
    slashvibe_psram_command_init_cb_t init;
    slashvibe_psram_command_status_cb_t format_status;
} slashvibe_psram_command_ops_t;

esp_err_t slashvibe_psram_command_handle(const char *arg,
                                         const slashvibe_psram_command_io_t *io,
                                         const slashvibe_psram_command_ops_t *ops,
                                         void *user_ctx);

#ifdef __cplusplus
}
#endif
