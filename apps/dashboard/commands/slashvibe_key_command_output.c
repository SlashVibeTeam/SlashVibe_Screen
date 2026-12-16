#include "slashvibe_key_command_output.h"

static void key_command_emit(const slashvibe_key_command_io_t *io,
                             void *user_ctx,
                             const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_key_command_emit_help(const slashvibe_key_command_io_t *io,
                                     void *user_ctx)
{
    key_command_emit(
        io,
        user_ctx,
        "SVDBG:KEY HELP UP DOWN LEFT RIGHT ENTER SKIP ADD DELETE STATUS NEXT APPROVE REJECT ESCAPE HOLD <UP|DOWN|STOP>");
}
