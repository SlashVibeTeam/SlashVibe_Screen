#include "slashvibe_main_demo_command_output.h"

#include <stdio.h>

static void main_demo_command_emit(const slashvibe_main_demo_command_io_t *io,
                                   void *user_ctx,
                                   const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_main_demo_command_emit_start(
    const slashvibe_main_demo_command_io_t *io,
    void *user_ctx)
{
    main_demo_command_emit(io, user_ctx, "SVDBG:MAIN DEMO START");
}

void slashvibe_main_demo_command_emit_stop(
    const slashvibe_main_demo_command_io_t *io,
    void *user_ctx)
{
    main_demo_command_emit(io, user_ctx, "SVDBG:MAIN DEMO STOP");
}

void slashvibe_main_demo_command_emit_status(
    bool running,
    const slashvibe_main_demo_command_io_t *io,
    void *user_ctx)
{
    char line[96];
    snprintf(line, sizeof(line), "SVDBG:MAIN DEMO STATUS running=%d", running ? 1 : 0);
    main_demo_command_emit(io, user_ctx, line);
}

void slashvibe_main_demo_command_emit_force(
    const slashvibe_main_demo_command_io_t *io,
    void *user_ctx)
{
    main_demo_command_emit(io, user_ctx, "SVDBG:MAIN DEMO FORCE");
}

esp_err_t slashvibe_main_demo_command_unknown(
    const char *arg,
    const slashvibe_main_demo_command_io_t *io,
    void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN MAIN %s", arg != NULL ? arg : "");
    main_demo_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
