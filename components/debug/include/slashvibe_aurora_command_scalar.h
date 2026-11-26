#pragma once

#include "esp_err.h"
#include "slashvibe_aurora_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_aurora_command_handle_float_range(
    const char *value,
    slashvibe_aurora_command_float_cb_t set,
    float min_value,
    float max_value,
    void *user_ctx);

esp_err_t slashvibe_aurora_command_handle_float(const char *value,
                                                slashvibe_aurora_command_float_cb_t set,
                                                void *user_ctx);

#ifdef __cplusplus
}
#endif
