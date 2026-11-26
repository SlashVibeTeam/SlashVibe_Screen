#pragma once

#include <stdint.h>

#include "esp_err.h"
#include "slashvibe_dashboard_command.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_ui_command_emit_cb_t)(const char *line, void *user_ctx);

typedef struct slashvibe_ui_command_io {
    slashvibe_ui_command_emit_cb_t emit;
    uint32_t (*connection_generation)(void);
    esp_err_t (*reply_bound)(const char *line, uint32_t generation, uint32_t timeout_ms);
} slashvibe_ui_command_io_t;

typedef struct slashvibe_ui_command_ops {
    const slashvibe_dashboard_command_ops_t *dashboard;
} slashvibe_ui_command_ops_t;

esp_err_t slashvibe_ui_command_handle(const char *arg,
                                      const slashvibe_ui_command_io_t *io,
                                      const slashvibe_ui_command_ops_t *ops,
                                      void *user_ctx);

#ifdef __cplusplus
}
#endif
