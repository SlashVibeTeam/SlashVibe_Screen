#pragma once

#include "esp_err.h"
#include "slashvibe_display_raw_command.h"
#include "slashvibe_hex_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_display_raw_command_emit_raw(
    const char *name,
    const slashvibe_hex_tx_command_t *parsed,
    esp_err_t ret,
    const slashvibe_display_raw_command_io_t *io,
    void *user_ctx);
void slashvibe_display_raw_command_emit_read(
    const char *name,
    const slashvibe_hex_rx_command_t *parsed,
    const uint8_t *data,
    esp_err_t ret,
    const slashvibe_display_raw_command_io_t *io,
    void *user_ctx);
esp_err_t slashvibe_display_raw_command_unknown(
    const char *name,
    const char *arg,
    const slashvibe_display_raw_command_io_t *io,
    void *user_ctx);

#ifdef __cplusplus
}
#endif
