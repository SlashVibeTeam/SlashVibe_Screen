#include "slashvibe_main_video_command_output.h"

#include <stdio.h>

static void main_video_command_emit(const slashvibe_main_video_command_io_t *io,
                                    void *user_ctx,
                                    const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

esp_err_t slashvibe_main_video_command_unknown(
    const char *arg,
    const slashvibe_main_video_command_io_t *io,
    void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN MAIN %s", arg != NULL ? arg : "");
    main_video_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}

esp_err_t slashvibe_main_video_command_emit_ret(
    const char *name,
    const char *value,
    esp_err_t ret,
    const slashvibe_main_video_command_io_t *io,
    void *user_ctx)
{
    char line[160];
    if(value != NULL) {
        snprintf(line, sizeof(line), "SVDBG:MAIN %s %s %s", name, value, esp_err_to_name(ret));
    } else {
        snprintf(line, sizeof(line), "SVDBG:MAIN %s %s", name, esp_err_to_name(ret));
    }
    main_video_command_emit(io, user_ctx, line);
    return ESP_OK;
}
