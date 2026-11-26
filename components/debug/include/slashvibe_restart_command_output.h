#pragma once

#include "esp_err.h"
#include "slashvibe_restart_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_restart_command_emit_request(const slashvibe_restart_command_io_t *io,
                                            void *user_ctx);
esp_err_t slashvibe_restart_command_unknown(const char *cmd,
                                            const slashvibe_restart_command_io_t *io,
                                            void *user_ctx);

#ifdef __cplusplus
}
#endif
