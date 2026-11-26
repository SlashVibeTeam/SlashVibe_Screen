#pragma once

#include "esp_err.h"
#include "slashvibe_aurora_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_aurora_command_handle_surface(const char *value,
                                                  slashvibe_aurora_command_surface_cb_t set,
                                                  void *user_ctx);

#ifdef __cplusplus
}
#endif
