#pragma once

#include "esp_err.h"
#include "dashboard_debug_types.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_debug_command_handle_key(const char *arg,
                                             const sv_dashboard_debug_io_t *io,
                                             const sv_dashboard_debug_ops_t *ops,
                                             void *user_ctx);

#ifdef __cplusplus
}
#endif
