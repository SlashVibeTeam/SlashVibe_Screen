#include "slashvibe_debug_command_output.h"

#include <stdio.h>

void slashvibe_debug_command_emit(const slashvibe_debug_command_io_t *io,
                                  void *user_ctx,
                                  const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_debug_command_emit_module_result(const char *name,
                                                esp_err_t ret,
                                                const slashvibe_debug_command_io_t *io,
                                                void *user_ctx)
{
    char line[96];
    snprintf(line, sizeof(line), "SVDBG:%s %s", name != NULL ? name : "", esp_err_to_name(ret));
    slashvibe_debug_command_emit(io, user_ctx, line);
}

void slashvibe_debug_command_emit_key_result(const char *arg,
                                             esp_err_t ret,
                                             const slashvibe_debug_command_io_t *io,
                                             void *user_ctx)
{
    char line[192];
    snprintf(line, sizeof(line), "SVDBG:KEY %s %s", arg != NULL ? arg : "", esp_err_to_name(ret));
    slashvibe_debug_command_emit(io, user_ctx, line);
}

esp_err_t slashvibe_debug_command_unknown(const char *cmd,
                                          const slashvibe_debug_command_io_t *io,
                                          void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN %s", cmd != NULL ? cmd : "");
    slashvibe_debug_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
