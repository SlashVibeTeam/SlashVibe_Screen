#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_lcd_runtime_command_emit_cb_t)(const char *line, void *user_ctx);
typedef esp_err_t (*slashvibe_lcd_runtime_command_bool_cb_t)(bool enabled, void *user_ctx);
typedef esp_err_t (*slashvibe_lcd_runtime_command_action_cb_t)(void *user_ctx);
typedef esp_err_t (*slashvibe_lcd_runtime_command_text_cb_t)(const char *value, void *user_ctx);
typedef void (*slashvibe_lcd_runtime_command_format_cb_t)(char *buf, size_t buf_size, void *user_ctx);

typedef struct {
    slashvibe_lcd_runtime_command_emit_cb_t emit;
} slashvibe_lcd_runtime_command_io_t;

typedef struct {
    slashvibe_lcd_runtime_command_text_cb_t set_init_profile;
    slashvibe_lcd_runtime_command_action_cb_t signal_walk_start;
    slashvibe_lcd_runtime_command_action_cb_t signal_walk_stop;
    slashvibe_lcd_runtime_command_text_cb_t set_pattern;
    slashvibe_lcd_runtime_command_bool_cb_t set_display_on;
    slashvibe_lcd_runtime_command_bool_cb_t set_invert;
    slashvibe_lcd_runtime_command_action_cb_t kick;
    slashvibe_lcd_runtime_command_format_cb_t format_pins;
} slashvibe_lcd_runtime_command_ops_t;

esp_err_t slashvibe_lcd_runtime_command_handle(const char *arg,
                                               const slashvibe_lcd_runtime_command_io_t *io,
                                               const slashvibe_lcd_runtime_command_ops_t *ops,
                                               void *user_ctx);

#ifdef __cplusplus
}
#endif
