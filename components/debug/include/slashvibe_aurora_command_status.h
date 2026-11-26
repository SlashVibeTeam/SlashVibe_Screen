#pragma once

#include "slashvibe_aurora_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_aurora_command_print_help(const slashvibe_aurora_command_io_t *io,
                                         void *user_ctx);
void slashvibe_aurora_command_print_status(const slashvibe_aurora_command_ops_t *ops,
                                           void *user_ctx);
void slashvibe_aurora_command_note_manual_control(const slashvibe_aurora_command_ops_t *ops,
                                                  void *user_ctx);

#ifdef __cplusplus
}
#endif
