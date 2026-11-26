#include "slashvibe_help_command_output.h"

#include <stdio.h>

#include "slashvibe_command_catalog.h"

static void help_command_emit(const slashvibe_help_command_io_t *io,
                              void *user_ctx,
                              const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_help_command_emit_help(const slashvibe_help_command_io_t *io,
                                      void *user_ctx)
{
    help_command_emit(io, user_ctx, slashvibe_command_catalog_help_line());
}

esp_err_t slashvibe_help_command_unknown(const char *cmd,
                                         const slashvibe_help_command_io_t *io,
                                         void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN HELP %s", cmd);
    help_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
