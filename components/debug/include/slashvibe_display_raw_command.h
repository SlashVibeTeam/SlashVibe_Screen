#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_display_raw_command_emit_cb_t)(const char *line, void *user_ctx);
typedef esp_err_t (*slashvibe_display_raw_command_tx_cb_t)(uint8_t command,
                                                           const uint8_t *data,
                                                           size_t data_len,
                                                           void *user_ctx);
typedef esp_err_t (*slashvibe_display_raw_command_rx_cb_t)(uint8_t command,
                                                           uint8_t *data,
                                                           size_t data_len,
                                                           void *user_ctx);

typedef struct {
    slashvibe_display_raw_command_emit_cb_t emit;
} slashvibe_display_raw_command_io_t;

typedef struct {
    slashvibe_display_raw_command_tx_cb_t tx;
    slashvibe_display_raw_command_rx_cb_t rx;
} slashvibe_display_raw_command_ops_t;

esp_err_t slashvibe_display_raw_command_handle(const char *target,
                                               const char *arg,
                                               const slashvibe_display_raw_command_io_t *io,
                                               const slashvibe_display_raw_command_ops_t *ops,
                                               void *user_ctx);

#ifdef __cplusplus
}
#endif
