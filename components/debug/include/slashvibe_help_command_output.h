#pragma once

#include "esp_err.h"
#include "slashvibe_help_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_help_command_emit_help(const slashvibe_help_command_io_t *io,
                                      void *user_ctx);
esp_err_t slashvibe_help_command_unknown(const char *cmd,
                                         const slashvibe_help_command_io_t *io,
                                         void *user_ctx);

#ifdef __cplusplus
}
#endif
