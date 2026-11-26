#include "slashvibe_main_start_command_output.h"

#include <stdio.h>

static void main_start_command_emit(const slashvibe_main_start_command_io_t *io,
                                    void *user_ctx,
                                    const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_main_start_command_emit_display_active(
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx)
{
    main_start_command_emit(io, user_ctx, "SVDBG:MAIN START ESP_ERR_INVALID_STATE display-active");
}

void slashvibe_main_start_command_emit_busy(
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx)
{
    main_start_command_emit(io, user_ctx, "SVDBG:MAIN START ESP_ERR_INVALID_STATE busy");
}

void slashvibe_main_start_command_emit_queued(
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx)
{
    main_start_command_emit(io, user_ctx, "SVDBG:MAIN START queued");
}

void slashvibe_main_start_command_emit_no_mem(
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx)
{
    main_start_command_emit(io, user_ctx, "SVDBG:MAIN START ESP_ERR_NO_MEM");
}

void slashvibe_main_start_command_emit_result(
    esp_err_t ret,
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx)
{
    char line[160];
    snprintf(line, sizeof(line), "SVDBG:MAIN START %s", esp_err_to_name(ret));
    main_start_command_emit(io, user_ctx, line);
}

esp_err_t slashvibe_main_start_command_unknown(
    const char *arg,
    const slashvibe_main_start_command_io_t *io,
    void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN MAIN %s", arg != NULL ? arg : "");
    main_start_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
