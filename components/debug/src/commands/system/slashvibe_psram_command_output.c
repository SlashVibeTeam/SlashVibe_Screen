#include "slashvibe_psram_command_output.h"

#include <stdio.h>

static void psram_command_emit(const slashvibe_psram_command_io_t *io,
                               void *user_ctx,
                               const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_psram_command_set_stage(const slashvibe_psram_command_io_t *io,
                                       void *user_ctx,
                                       const char *stage)
{
    if(io != NULL && io->set_stage != NULL) {
        io->set_stage(stage, user_ctx);
    }
}

esp_err_t slashvibe_psram_command_emit_status(const slashvibe_psram_command_ops_t *ops,
                                              const slashvibe_psram_command_io_t *io,
                                              void *user_ctx)
{
    if(ops == NULL || ops->format_status == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char status[220];
    char line[256];
    ops->format_status(status, sizeof(status), user_ctx);
    snprintf(line, sizeof(line), "SVDBG:PSRAM STATUS %s", status);
    psram_command_emit(io, user_ctx, line);
    return ESP_OK;
}

esp_err_t slashvibe_psram_command_emit_init_result(
    const slashvibe_psram_command_ops_t *ops,
    const slashvibe_psram_command_io_t *io,
    void *user_ctx,
    esp_err_t ret)
{
    if(ops == NULL || ops->format_status == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char status[220];
    char line[288];
    ops->format_status(status, sizeof(status), user_ctx);
    snprintf(line, sizeof(line), "SVDBG:PSRAM INIT %s %s", esp_err_to_name(ret), status);
    psram_command_emit(io, user_ctx, line);
    return ESP_OK;
}

esp_err_t slashvibe_psram_command_unknown(const char *arg,
                                          const slashvibe_psram_command_io_t *io,
                                          void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN PSRAM %s", arg);
    psram_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
