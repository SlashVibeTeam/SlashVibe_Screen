#include "slashvibe_restart_command.h"

#include <string.h>

#include "slashvibe_restart_command_output.h"

esp_err_t slashvibe_restart_command_handle(const char *cmd,
                                           const slashvibe_restart_command_io_t *io,
                                           const slashvibe_restart_command_ops_t *ops,
                                           void *user_ctx)
{
    if(cmd == NULL) {
        cmd = "";
    }
    while(*cmd == ' ') {
        cmd++;
    }

    if(strcmp(cmd, "RESTART") == 0) {
        slashvibe_restart_command_emit_request(io, user_ctx);
        if(ops != NULL && ops->request_restart != NULL) {
            ops->request_restart(user_ctx);
        }
        return ESP_OK;
    }

    return slashvibe_restart_command_unknown(cmd, io, user_ctx);
}
