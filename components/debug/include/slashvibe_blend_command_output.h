#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "slashvibe_blend_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_blend_command_emit_status(const slashvibe_blend_command_ops_t *ops,
                                              const slashvibe_blend_command_io_t *io,
                                              void *user_ctx);
void slashvibe_blend_command_emit_enabled(const slashvibe_blend_command_io_t *io,
                                          void *user_ctx,
                                          bool enabled);
esp_err_t slashvibe_blend_command_unknown(const char *arg,
                                          const slashvibe_blend_command_io_t *io,
                                          void *user_ctx);

#ifdef __cplusplus
}
#endif
