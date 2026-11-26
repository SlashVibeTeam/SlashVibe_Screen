#include "slashvibe_dashboard_command_output.h"

#include <stddef.h>

void slashvibe_dashboard_command_emit(const slashvibe_dashboard_command_io_t *io,
                                      void *user_ctx,
                                      const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}
