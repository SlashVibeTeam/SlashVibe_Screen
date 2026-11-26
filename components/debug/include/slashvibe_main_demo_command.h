#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_main_demo_command_emit_cb_t)(const char *line, void *user_ctx);
typedef void (*slashvibe_main_demo_command_action_cb_t)(void *user_ctx);
typedef bool (*slashvibe_main_demo_command_is_running_cb_t)(void *user_ctx);

typedef struct {
    slashvibe_main_demo_command_emit_cb_t emit;
} slashvibe_main_demo_command_io_t;

typedef struct {
    slashvibe_main_demo_command_action_cb_t start;
    slashvibe_main_demo_command_action_cb_t stop;
    slashvibe_main_demo_command_is_running_cb_t is_running;
    slashvibe_main_demo_command_action_cb_t force_update;
} slashvibe_main_demo_command_ops_t;

esp_err_t slashvibe_main_demo_command_handle(const char *arg,
                                             const slashvibe_main_demo_command_io_t *io,
                                             const slashvibe_main_demo_command_ops_t *ops,
                                             void *user_ctx);

#ifdef __cplusplus
}
#endif
