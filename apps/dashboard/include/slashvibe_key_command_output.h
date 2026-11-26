#pragma once

#include "slashvibe_key_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_key_command_emit_help(const slashvibe_key_command_io_t *io,
                                     void *user_ctx);

#ifdef __cplusplus
}
#endif
