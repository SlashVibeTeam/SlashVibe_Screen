#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "slashvibe_dashboard_command.h"
#include "slashvibe_dashboard_command_dispatch_value.h"

#ifdef __cplusplus
extern "C" {
#endif

bool slashvibe_dashboard_command_dispatch_action(const slashvibe_dashboard_dispatch_value_t *dispatch_value,
                                                 const slashvibe_dashboard_command_io_t *io,
                                                 const slashvibe_dashboard_command_ops_t *ops,
                                                 void *user_ctx,
                                                 esp_err_t *out_ret,
                                                 bool *out_print_status);

#ifdef __cplusplus
}
#endif
