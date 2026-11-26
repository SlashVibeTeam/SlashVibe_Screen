#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_help_command_emit_cb_t)(const char *line, void *user_ctx);

typedef struct {
    slashvibe_help_command_emit_cb_t emit;
} slashvibe_help_command_io_t;

esp_err_t slashvibe_help_command_handle(const char *cmd,
                                        const slashvibe_help_command_io_t *io,
                                        void *user_ctx);

#ifdef __cplusplus
}
#endif
