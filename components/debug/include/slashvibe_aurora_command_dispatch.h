#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "slashvibe_aurora_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_aurora_command_dispatch_locked(const char *arg,
                                                   const slashvibe_aurora_command_ops_t *ops,
                                                   void *user_ctx,
                                                   bool *print_status);

#ifdef __cplusplus
}
#endif
