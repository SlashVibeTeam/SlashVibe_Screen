#include "slashvibe_dashboard_command_help.h"

#include "slashvibe_dashboard_command_help_text.h"
#include "slashvibe_dashboard_command_output.h"

void slashvibe_dashboard_command_print_help(const slashvibe_dashboard_command_io_t *io,
                                            void *user_ctx)
{
    slashvibe_dashboard_command_emit(io, user_ctx, slashvibe_dashboard_command_help_text());
}
