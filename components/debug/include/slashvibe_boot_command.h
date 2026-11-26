#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t strap;
    int gpio35;
    int gpio36;
    int gpio37;
    int gpio38;
} slashvibe_boot_command_status_t;

typedef void (*slashvibe_boot_command_emit_cb_t)(const char *line, void *user_ctx);
typedef void (*slashvibe_boot_command_status_cb_t)(slashvibe_boot_command_status_t *status,
                                                   void *user_ctx);
typedef void (*slashvibe_boot_command_replay_timeline_cb_t)(void *user_ctx);

typedef struct {
    slashvibe_boot_command_emit_cb_t emit;
} slashvibe_boot_command_io_t;

typedef struct {
    slashvibe_boot_command_status_cb_t get_status;
    slashvibe_boot_command_replay_timeline_cb_t replay_timeline;
} slashvibe_boot_command_ops_t;

esp_err_t slashvibe_boot_command_handle(const char *cmd,
                                        const slashvibe_boot_command_io_t *io,
                                        const slashvibe_boot_command_ops_t *ops,
                                        void *user_ctx);

#ifdef __cplusplus
}
#endif
