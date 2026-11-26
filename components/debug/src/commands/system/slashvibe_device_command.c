#include "slashvibe_device_command.h"

#include <string.h>

#include "slashvibe_device_command_output.h"

static bool device_command_get_status(const slashvibe_device_command_ops_t *ops,
                                      sv_device_query_t query, void *user_ctx,
                                      slashvibe_device_command_status_t *status)
{
    if(ops == NULL || ops->get_status == NULL || status == NULL) {
        return false;
    }
    memset(status, 0, sizeof(*status));
    ops->get_status(query, status, user_ctx);
    return true;
}

esp_err_t slashvibe_device_command_handle(const char *cmd,
                                          const slashvibe_device_command_io_t *io,
                                          const slashvibe_device_command_ops_t *ops,
                                          void *user_ctx)
{
    if(cmd == NULL) {
        cmd = "";
    }
    while(*cmd == ' ') {
        cmd++;
    }

    slashvibe_device_command_status_t status;
    if(strcmp(cmd, "ID") == 0) {
        if(!device_command_get_status(ops, SV_DEVICE_QUERY_ID, user_ctx, &status)) {
            return ESP_ERR_INVALID_ARG;
        }
        slashvibe_device_command_emit_id(io, user_ctx, &status);
        return ESP_OK;
    }

    static const struct { const char *command; sv_device_query_t query; } reads[] = {
        {"STATUS", SV_DEVICE_QUERY_STATUS},
        {"STATUS OTA", SV_DEVICE_QUERY_OTA},
        {"STATUS HEAP", SV_DEVICE_QUERY_HEAP},
        {"STATUS AUDIO", SV_DEVICE_QUERY_AUDIO},
        {"STATUS DISPLAY", SV_DEVICE_QUERY_DISPLAY},
        {"STATUS SETTINGS", SV_DEVICE_QUERY_SETTINGS},
        {"STATUS POGO", SV_DEVICE_QUERY_POGO},
    };
    for(size_t i = 0; i < sizeof(reads)/sizeof(reads[0]); ++i) {
        if(strcmp(cmd, reads[i].command) == 0) {
            if(!device_command_get_status(ops, reads[i].query, user_ctx, &status)) return ESP_ERR_INVALID_ARG;
            slashvibe_device_command_emit_status(reads[i].query, io, user_ctx, &status);
            return ESP_OK;
        }
    }

    if(strcmp(cmd, "HEALTH") == 0) {
        if(!device_command_get_status(ops, SV_DEVICE_QUERY_HEALTH, user_ctx, &status)) {
            return ESP_ERR_INVALID_ARG;
        }
        slashvibe_device_command_emit_health(io, user_ctx, &status);
        return ESP_OK;
    }

    return slashvibe_device_command_emit_unknown(io, user_ctx, cmd);
}
