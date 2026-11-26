#include "slashvibe_beep_command.h"

#include <string.h>

#include "slashvibe_beep_command_output.h"

esp_err_t slashvibe_beep_command_handle(const char *cmd,
                                        const slashvibe_beep_command_io_t *io,
                                        const slashvibe_beep_command_ops_t *ops,
                                        void *user_ctx)
{
    if(cmd == NULL) {
        cmd = "";
    }
    while(*cmd == ' ') {
        cmd++;
    }

    if(strcmp(cmd, "BEEP") == 0) {
        if(ops == NULL || ops->play == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        (void)ops->play(user_ctx);
        return ESP_OK;
    }

    return slashvibe_beep_command_unknown(cmd, io, user_ctx);
}
