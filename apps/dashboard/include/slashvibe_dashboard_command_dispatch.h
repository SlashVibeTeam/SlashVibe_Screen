#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "slashvibe_dashboard_command.h"

#ifdef __cplusplus
extern "C" {
#endif

bool slashvibe_dashboard_command_dispatch(const char *arg,
                                          const slashvibe_dashboard_command_io_t *io,
                                          const slashvibe_dashboard_command_ops_t *ops,
                                          void *user_ctx,
                                          esp_err_t *out_ret,
                                          bool *out_print_status);

#ifdef __cplusplus
}
#endif
