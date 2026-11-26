#include "slashvibe_beep_command_output.h"

#include <stdio.h>

static void beep_command_emit(const slashvibe_beep_command_io_t *io,
                              void *user_ctx,
                              const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

esp_err_t slashvibe_beep_command_unknown(const char *cmd,
                                         const slashvibe_beep_command_io_t *io,
                                         void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN BEEP %s", cmd);
    beep_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
