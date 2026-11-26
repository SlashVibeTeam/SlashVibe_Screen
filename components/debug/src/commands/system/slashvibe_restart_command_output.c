#include "slashvibe_restart_command_output.h"

#include <stdio.h>

static void restart_command_emit(const slashvibe_restart_command_io_t *io,
                                 void *user_ctx,
                                 const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_restart_command_emit_request(const slashvibe_restart_command_io_t *io,
                                            void *user_ctx)
{
    restart_command_emit(io, user_ctx, "SVDBG:RESTART");
}

esp_err_t slashvibe_restart_command_unknown(const char *cmd,
                                            const slashvibe_restart_command_io_t *io,
                                            void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN RESTART %s", cmd);
    restart_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
