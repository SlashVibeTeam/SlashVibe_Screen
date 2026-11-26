#pragma once

#include "esp_err.h"
#include "slashvibe_aurora_command.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_aurora_command_handle_choice(
    const char *value,
    slashvibe_aurora_command_count_cb_t count,
    slashvibe_aurora_command_dir_cb_t cycle,
    slashvibe_aurora_command_index_cb_t set,
    void *user_ctx);

#ifdef __cplusplus
}
#endif
