#pragma once

#include "esp_err.h"
#include "slashvibe_debug_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_debug_command_emit(const slashvibe_debug_command_io_t *io,
                                  void *user_ctx,
                                  const char *line);

void slashvibe_debug_command_emit_module_result(const char *name,
                                                esp_err_t ret,
                                                const slashvibe_debug_command_io_t *io,
                                                void *user_ctx);
void slashvibe_debug_command_emit_key_result(const char *arg,
                                             esp_err_t ret,
                                             const slashvibe_debug_command_io_t *io,
                                             void *user_ctx);

esp_err_t slashvibe_debug_command_unknown(const char *cmd,
                                          const slashvibe_debug_command_io_t *io,
                                          void *user_ctx);

#ifdef __cplusplus
}
#endif
