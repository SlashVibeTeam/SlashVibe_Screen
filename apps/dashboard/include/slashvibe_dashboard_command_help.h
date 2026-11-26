#pragma once

#include "slashvibe_dashboard_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_dashboard_command_print_help(const slashvibe_dashboard_command_io_t *io,
                                            void *user_ctx);

#ifdef __cplusplus
}
#endif
