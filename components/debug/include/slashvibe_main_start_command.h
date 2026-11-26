#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_main_start_command_emit_cb_t)(const char *line, void *user_ctx);
typedef bool (*slashvibe_main_start_command_state_cb_t)(void *user_ctx);
typedef esp_err_t (*slashvibe_main_start_command_queue_cb_t)(const char *profile, void *user_ctx);

typedef struct {
    slashvibe_main_start_command_emit_cb_t emit;
} slashvibe_main_start_command_io_t;

typedef struct {
    slashvibe_main_start_command_state_cb_t display_active;
    slashvibe_main_start_command_state_cb_t start_busy;
    slashvibe_main_start_command_queue_cb_t queue_start;
} slashvibe_main_start_command_ops_t;

esp_err_t slashvibe_main_start_command_handle(const char *arg,
                                              const char *default_profile,
                                              const slashvibe_main_start_command_io_t *io,
                                              const slashvibe_main_start_command_ops_t *ops,
                                              void *user_ctx);

#ifdef __cplusplus
}
#endif
