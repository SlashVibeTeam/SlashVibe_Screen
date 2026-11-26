#pragma once

#include "esp_err.h"
#include "slashvibe_fade_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_fade_command_emit(const slashvibe_fade_command_io_t *io,
                                 void *user_ctx,
                                 const char *line);
esp_err_t slashvibe_fade_command_start(void *user_ctx,
                                       slashvibe_fade_command_start_cb_t cb,
                                       const char *label,
                                       const slashvibe_fade_command_io_t *io);
esp_err_t slashvibe_fade_command_snapshot(const slashvibe_fade_command_ops_t *ops,
                                          void *user_ctx,
                                          const slashvibe_fade_command_io_t *io,
                                          bool enabled);
esp_err_t slashvibe_fade_command_emit_status(const slashvibe_fade_command_ops_t *ops,
                                             void *user_ctx,
                                             const slashvibe_fade_command_io_t *io);
esp_err_t slashvibe_fade_command_unknown(const char *arg,
                                         const slashvibe_fade_command_io_t *io,
                                         void *user_ctx);

#ifdef __cplusplus
}
#endif
