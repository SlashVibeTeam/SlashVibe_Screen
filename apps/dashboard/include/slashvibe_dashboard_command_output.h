#pragma once

#include "slashvibe_dashboard_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_dashboard_command_emit(const slashvibe_dashboard_command_io_t *io,
                                      void *user_ctx,
                                      const char *line);

#ifdef __cplusplus
}
#endif
