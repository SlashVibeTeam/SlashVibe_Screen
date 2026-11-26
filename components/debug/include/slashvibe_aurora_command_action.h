#pragma once

#include "esp_err.h"
#include "slashvibe_aurora_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_aurora_command_handle_void(slashvibe_aurora_command_void_cb_t run,
                                               void *user_ctx);

#ifdef __cplusplus
}
#endif
