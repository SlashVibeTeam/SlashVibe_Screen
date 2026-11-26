#include "slashvibe_main_demo_command.h"
#include "slashvibe_main_demo_command_output.h"

#include <string.h>

esp_err_t slashvibe_main_demo_command_handle(const char *arg,
                                             const slashvibe_main_demo_command_io_t *io,
                                             const slashvibe_main_demo_command_ops_t *ops,
                                             void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strcmp(arg, "DEMO START") == 0) {
        if(ops == NULL || ops->start == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        ops->start(user_ctx);
        slashvibe_main_demo_command_emit_start(io, user_ctx);
        return ESP_OK;
    }

    if(strcmp(arg, "DEMO STOP") == 0) {
        if(ops == NULL || ops->stop == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        ops->stop(user_ctx);
        slashvibe_main_demo_command_emit_stop(io, user_ctx);
        return ESP_OK;
    }

    if(strcmp(arg, "DEMO STATUS") == 0) {
        if(ops == NULL || ops->is_running == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        slashvibe_main_demo_command_emit_status(ops->is_running(user_ctx), io, user_ctx);
        return ESP_OK;
    }

    if(strcmp(arg, "DEMO FORCE") == 0) {
        if(ops == NULL || ops->force_update == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        ops->force_update(user_ctx);
        slashvibe_main_demo_command_emit_force(io, user_ctx);
        return ESP_OK;
    }

    return slashvibe_main_demo_command_unknown(arg, io, user_ctx);
}
