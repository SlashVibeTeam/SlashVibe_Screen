#pragma once

#include "esp_err.h"
#include "slashvibe_ui_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_ui_command_handle_dashboard(const char *arg,
                                                const slashvibe_ui_command_io_t *io,
                                                const slashvibe_ui_command_ops_t *ops,
                                                void *user_ctx);

#ifdef __cplusplus
}
#endif
