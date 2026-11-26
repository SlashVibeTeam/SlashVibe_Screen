#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_beep_command_emit_cb_t)(const char *line, void *user_ctx);
typedef esp_err_t (*slashvibe_beep_command_play_cb_t)(void *user_ctx);

typedef struct {
    slashvibe_beep_command_emit_cb_t emit;
} slashvibe_beep_command_io_t;

typedef struct {
    slashvibe_beep_command_play_cb_t play;
} slashvibe_beep_command_ops_t;

esp_err_t slashvibe_beep_command_handle(const char *cmd,
                                        const slashvibe_beep_command_io_t *io,
                                        const slashvibe_beep_command_ops_t *ops,
                                        void *user_ctx);

#ifdef __cplusplus
}
#endif
