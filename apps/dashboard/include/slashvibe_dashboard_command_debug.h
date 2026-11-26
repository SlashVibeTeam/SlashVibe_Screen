#pragma once

#include "esp_err.h"
#include "slashvibe_dashboard_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_dashboard_command_handle_debug(const char *value,
                                                   const slashvibe_dashboard_command_io_t *io,
                                                   void *user_ctx);

#ifdef __cplusplus
}
#endif
