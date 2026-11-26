#include "slashvibe_fade_command_output.h"

#include <stdio.h>

void slashvibe_fade_command_emit(const slashvibe_fade_command_io_t *io,
                                 void *user_ctx,
                                 const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

esp_err_t slashvibe_fade_command_start(void *user_ctx,
                                       slashvibe_fade_command_start_cb_t cb,
                                       const char *label,
                                       const slashvibe_fade_command_io_t *io)
{
    if(cb == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = cb(user_ctx);
    char line[80];
    snprintf(line, sizeof(line), "SVDBG:FADE %s %s", label, esp_err_to_name(ret));
    slashvibe_fade_command_emit(io, user_ctx, line);
    return ESP_OK;
}

esp_err_t slashvibe_fade_command_snapshot(const slashvibe_fade_command_ops_t *ops,
                                          void *user_ctx,
                                          const slashvibe_fade_command_io_t *io,
                                          bool enabled)
{
    if(ops == NULL || ops->set_snapshot_enabled == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = ops->set_snapshot_enabled(enabled, user_ctx);
    char line[96];
    snprintf(line,
             sizeof(line),
             "SVDBG:FADE SNAPSHOT %s %s",
             enabled ? "ON" : "OFF",
             esp_err_to_name(ret));
    slashvibe_fade_command_emit(io, user_ctx, line);
    return ESP_OK;
}

esp_err_t slashvibe_fade_command_emit_status(const slashvibe_fade_command_ops_t *ops,
                                             void *user_ctx,
                                             const slashvibe_fade_command_io_t *io)
{
    if(ops == NULL || ops->format_status == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char status[1024];
    char line[1088];
    ops->format_status(status, sizeof(status), user_ctx);
    snprintf(line, sizeof(line), "SVDBG:FADE STATUS %s", status);
    slashvibe_fade_command_emit(io, user_ctx, line);
    return ESP_OK;
}

esp_err_t slashvibe_fade_command_unknown(const char *arg,
                                         const slashvibe_fade_command_io_t *io,
                                         void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN FADE %s", arg);
    slashvibe_fade_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
