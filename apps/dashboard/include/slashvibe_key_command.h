#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef esp_err_t (*slashvibe_key_command_lock_cb_t)(uint32_t timeout_ms, void *user_ctx);
typedef void (*slashvibe_key_command_unlock_cb_t)(void *user_ctx);
typedef void (*slashvibe_key_command_before_cb_t)(void *user_ctx);
typedef void (*slashvibe_key_command_key_cb_t)(uint32_t key, void *user_ctx);
typedef void (*slashvibe_key_command_emit_cb_t)(const char *line, void *user_ctx);

typedef struct slashvibe_key_command_io {
    slashvibe_key_command_lock_cb_t lock;
    slashvibe_key_command_unlock_cb_t unlock;
    slashvibe_key_command_before_cb_t before_key;
    slashvibe_key_command_key_cb_t handle_key;
    slashvibe_key_command_emit_cb_t emit;
} slashvibe_key_command_io_t;

esp_err_t slashvibe_key_command_handle(const char *name,
                                       const slashvibe_key_command_io_t *io,
                                       void *user_ctx);

#ifdef __cplusplus
}
#endif
