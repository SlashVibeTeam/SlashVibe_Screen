#include "slashvibe_help_command.h"

#include <string.h>

#include "slashvibe_help_command_output.h"

esp_err_t slashvibe_help_command_handle(const char *cmd,
                                        const slashvibe_help_command_io_t *io,
                                        void *user_ctx)
{
    if(cmd == NULL) {
        cmd = "";
    }
    while(*cmd == ' ') {
        cmd++;
    }

    if(strcmp(cmd, "HELP") == 0) {
        slashvibe_help_command_emit_help(io, user_ctx);
        return ESP_OK;
    }

    return slashvibe_help_command_unknown(cmd, io, user_ctx);
}
