#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_aurora_command.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool locked;
} slashvibe_aurora_command_lock_t;

esp_err_t slashvibe_aurora_command_lock_begin(slashvibe_aurora_command_lock_t *lock,
                                              const slashvibe_aurora_command_io_t *io,
                                              uint32_t timeout_ms,
                                              void *user_ctx);
void slashvibe_aurora_command_lock_end(slashvibe_aurora_command_lock_t *lock,
                                       const slashvibe_aurora_command_io_t *io,
                                       void *user_ctx);

#ifdef __cplusplus
}
#endif
