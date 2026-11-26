#include "slashvibe_aurora_command_status.h"

static void aurora_command_emit(const slashvibe_aurora_command_io_t *io,
                                void *user_ctx,
                                const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_aurora_command_print_help(const slashvibe_aurora_command_io_t *io,
                                         void *user_ctx)
{
    aurora_command_emit(io,
                        user_ctx,
                        "SVDBG:AURORA HELP STATUS PRESET <NEXT|PREV|0..4> LAYOUT <NEXT|PREV|0..2> SURFACE <LIGHT|DARK> WAKE <0|1> AUTO <0|1> AMP <scale> SPEED <scale> BRIGHT <scale> HUE <deg> AUDIO <0|1> LEVEL <AUTO|0..1> RESET");
}

void slashvibe_aurora_command_print_status(const slashvibe_aurora_command_ops_t *ops,
                                           void *user_ctx)
{
    if(ops != NULL && ops->status != NULL) {
        ops->status(user_ctx);
    }
}

void slashvibe_aurora_command_note_manual_control(const slashvibe_aurora_command_ops_t *ops,
                                                  void *user_ctx)
{
    if(ops != NULL && ops->note_manual_control != NULL) {
        ops->note_manual_control(user_ctx);
    }
}
