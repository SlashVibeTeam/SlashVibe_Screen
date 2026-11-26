#include "slashvibe_blend_command_output.h"

#include <stdio.h>

static void blend_command_emit(const slashvibe_blend_command_io_t *io,
                               void *user_ctx,
                               const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

esp_err_t slashvibe_blend_command_emit_status(const slashvibe_blend_command_ops_t *ops,
                                              const slashvibe_blend_command_io_t *io,
                                              void *user_ctx)
{
    if(ops == NULL || ops->format_status == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char status[384];
    char line[432];
    ops->format_status(status, sizeof(status), user_ctx);
    snprintf(line, sizeof(line), "SVDBG:BLEND STATUS %s", status);
    blend_command_emit(io, user_ctx, line);
    return ESP_OK;
}

void slashvibe_blend_command_emit_enabled(const slashvibe_blend_command_io_t *io,
                                          void *user_ctx,
                                          bool enabled)
{
    blend_command_emit(io, user_ctx, enabled ? "SVDBG:BLEND ON ESP_OK" : "SVDBG:BLEND OFF ESP_OK");
}

esp_err_t slashvibe_blend_command_unknown(const char *arg,
                                          const slashvibe_blend_command_io_t *io,
                                          void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN BLEND %s", arg);
    blend_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
