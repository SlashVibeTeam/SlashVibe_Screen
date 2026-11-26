#pragma once

#include "esp_err.h"
#include "slashvibe_boot_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_boot_command_emit_status(const slashvibe_boot_command_status_t *status,
                                        const slashvibe_boot_command_io_t *io,
                                        void *user_ctx);
esp_err_t slashvibe_boot_command_unknown(const char *cmd,
                                         const slashvibe_boot_command_io_t *io,
                                         void *user_ctx);

#ifdef __cplusplus
}
#endif
