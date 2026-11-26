#include "slashvibe_boot_command.h"
#include "slashvibe_boot_command_output.h"

#include <string.h>

esp_err_t slashvibe_boot_command_handle(const char *cmd,
                                        const slashvibe_boot_command_io_t *io,
                                        const slashvibe_boot_command_ops_t *ops,
                                        void *user_ctx)
{
    if(cmd == NULL) {
        cmd = "";
    }
    while(*cmd == ' ') {
        cmd++;
    }

    if(strcmp(cmd, "BOOT") == 0) {
        if(ops == NULL || ops->get_status == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        slashvibe_boot_command_status_t status = {0};
        ops->get_status(&status, user_ctx);
        slashvibe_boot_command_emit_status(&status, io, user_ctx);
        return ESP_OK;
    }

    if(strcmp(cmd, "BOOT TIMELINE") == 0) {
        if(ops == NULL || ops->replay_timeline == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        ops->replay_timeline(user_ctx);
        return ESP_OK;
    }

    return slashvibe_boot_command_unknown(cmd, io, user_ctx);
}
