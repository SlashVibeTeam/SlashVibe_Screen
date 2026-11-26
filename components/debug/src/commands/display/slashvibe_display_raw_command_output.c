#include "slashvibe_display_raw_command_output.h"

#include <stdio.h>

static void display_raw_command_emit(const slashvibe_display_raw_command_io_t *io,
                                     void *user_ctx,
                                     const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_display_raw_command_emit_raw(
    const char *name,
    const slashvibe_hex_tx_command_t *parsed,
    esp_err_t ret,
    const slashvibe_display_raw_command_io_t *io,
    void *user_ctx)
{
    char line[160];
    snprintf(line,
             sizeof(line),
             "SVDBG:%s RAW 0x%02lx len=%u %s",
             name,
             parsed->command_value & 0xFFUL,
             (unsigned)parsed->data_len,
             esp_err_to_name(ret));
    display_raw_command_emit(io, user_ctx, line);
}

void slashvibe_display_raw_command_emit_read(
    const char *name,
    const slashvibe_hex_rx_command_t *parsed,
    const uint8_t *data,
    esp_err_t ret,
    const slashvibe_display_raw_command_io_t *io,
    void *user_ctx)
{
    char hex[3 * 16 + 1] = {0};
    slashvibe_hex_format_bytes(data, parsed->data_len, hex, sizeof(hex));

    char line[192];
    snprintf(line,
             sizeof(line),
             "SVDBG:%s READ 0x%02lx len=%u data=%s %s",
             name,
             parsed->command_value & 0xFFUL,
             (unsigned)parsed->data_len,
             hex,
             esp_err_to_name(ret));
    display_raw_command_emit(io, user_ctx, line);
}

esp_err_t slashvibe_display_raw_command_unknown(
    const char *name,
    const char *arg,
    const slashvibe_display_raw_command_io_t *io,
    void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN %s %s", name, arg != NULL ? arg : "");
    display_raw_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
