#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "slashvibe_debug_command.h"

#ifdef __cplusplus
extern "C" {
#endif

bool slashvibe_debug_command_dispatch(const char *cmd,
                                      const slashvibe_debug_command_io_t *io,
                                      const slashvibe_debug_command_ops_t *ops,
                                      void *user_ctx,
                                      esp_err_t *out_ret);

#ifdef __cplusplus
}
#endif
