#include "slashvibe_main_start_command.h"
#include "slashvibe_main_start_command_output.h"

#include <string.h>

#include "slashvibe_main_profile.h"

esp_err_t slashvibe_main_start_command_handle(const char *arg,
                                              const char *default_profile,
                                              const slashvibe_main_start_command_io_t *io,
                                              const slashvibe_main_start_command_ops_t *ops,
                                              void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strcmp(arg, "START") != 0 && strncmp(arg, "START ", 6) != 0) {
        return slashvibe_main_start_command_unknown(arg, io, user_ctx);
    }

    if(ops == NULL || ops->queue_start == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if(ops->display_active != NULL && ops->display_active(user_ctx)) {
        slashvibe_main_start_command_emit_display_active(io, user_ctx);
        return ESP_ERR_INVALID_STATE;
    }

    if(ops->start_busy != NULL && ops->start_busy(user_ctx)) {
        slashvibe_main_start_command_emit_busy(io, user_ctx);
        return ESP_ERR_INVALID_STATE;
    }

    const char *profile_arg = strcmp(arg, "START") == 0 ? NULL : arg + 6;
    const char *profile = slashvibe_main_start_profile_normalize(profile_arg, default_profile);
    esp_err_t ret = ops->queue_start(profile, user_ctx);
    if(ret == ESP_OK) {
        slashvibe_main_start_command_emit_queued(io, user_ctx);
        return ESP_OK;
    }

    if(ret == ESP_ERR_NO_MEM) {
        slashvibe_main_start_command_emit_no_mem(io, user_ctx);
        return ret;
    }

    slashvibe_main_start_command_emit_result(ret, io, user_ctx);
    return ret;
}
