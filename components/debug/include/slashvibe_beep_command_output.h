#pragma once

#include "esp_err.h"
#include "slashvibe_beep_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_beep_command_unknown(const char *cmd,
                                         const slashvibe_beep_command_io_t *io,
                                         void *user_ctx);

#ifdef __cplusplus
}
#endif
