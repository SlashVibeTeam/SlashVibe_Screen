#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_AURORA_SURFACE_DARK = 0,
    SLASHVIBE_AURORA_SURFACE_LIGHT = 1,
} slashvibe_aurora_command_surface_t;

typedef esp_err_t (*slashvibe_aurora_command_lock_cb_t)(uint32_t timeout_ms, void *user_ctx);
typedef void (*slashvibe_aurora_command_unlock_cb_t)(void *user_ctx);
typedef void (*slashvibe_aurora_command_emit_cb_t)(const char *line, void *user_ctx);
typedef void (*slashvibe_aurora_command_void_cb_t)(void *user_ctx);
typedef int (*slashvibe_aurora_command_count_cb_t)(void *user_ctx);
typedef void (*slashvibe_aurora_command_dir_cb_t)(int dir, void *user_ctx);
typedef void (*slashvibe_aurora_command_index_cb_t)(int index, void *user_ctx);
typedef void (*slashvibe_aurora_command_bool_cb_t)(bool enabled, void *user_ctx);
typedef void (*slashvibe_aurora_command_float_cb_t)(float value, void *user_ctx);
typedef void (*slashvibe_aurora_command_surface_cb_t)(slashvibe_aurora_command_surface_t surface,
                                                      void *user_ctx);

typedef struct {
    slashvibe_aurora_command_lock_cb_t lock;
    slashvibe_aurora_command_unlock_cb_t unlock;
    slashvibe_aurora_command_emit_cb_t emit;
} slashvibe_aurora_command_io_t;

typedef struct {
    slashvibe_aurora_command_void_cb_t status;
    slashvibe_aurora_command_count_cb_t preset_count;
    slashvibe_aurora_command_dir_cb_t preset_cycle;
    slashvibe_aurora_command_index_cb_t preset_set;
    slashvibe_aurora_command_count_cb_t layout_count;
    slashvibe_aurora_command_dir_cb_t layout_cycle;
    slashvibe_aurora_command_index_cb_t layout_set;
    slashvibe_aurora_command_surface_cb_t surface_set;
    slashvibe_aurora_command_bool_cb_t auto_set;
    slashvibe_aurora_command_bool_cb_t wake_set;
    slashvibe_aurora_command_float_cb_t amplitude_set;
    slashvibe_aurora_command_float_cb_t speed_set;
    slashvibe_aurora_command_float_cb_t brightness_set;
    slashvibe_aurora_command_float_cb_t hue_set;
    slashvibe_aurora_command_bool_cb_t audio_set;
    slashvibe_aurora_command_void_cb_t level_auto;
    slashvibe_aurora_command_float_cb_t level_set;
    slashvibe_aurora_command_void_cb_t reset;
    slashvibe_aurora_command_void_cb_t note_manual_control;
} slashvibe_aurora_command_ops_t;

esp_err_t slashvibe_aurora_command_handle(const char *arg,
                                          const slashvibe_aurora_command_io_t *io,
                                          const slashvibe_aurora_command_ops_t *ops,
                                          void *user_ctx);

#ifdef __cplusplus
}
#endif
