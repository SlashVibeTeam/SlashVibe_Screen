#include "slashvibe_display_raw_command.h"
#include "slashvibe_display_raw_command_output.h"

#include <string.h>

#include "slashvibe_hex_command.h"

static const char *display_raw_command_target(const char *target)
{
    return (target != NULL && target[0] != '\0') ? target : "DISPLAY";
}

esp_err_t slashvibe_display_raw_command_handle(const char *target,
                                               const char *arg,
                                               const slashvibe_display_raw_command_io_t *io,
                                               const slashvibe_display_raw_command_ops_t *ops,
                                               void *user_ctx)
{
    const char *name = display_raw_command_target(target);
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strncmp(arg, "RAW ", 4) == 0) {
        slashvibe_hex_tx_command_t parsed;
        esp_err_t ret = slashvibe_hex_parse_tx_command(arg + 4, &parsed);
        if(ret == ESP_OK) {
            if(ops == NULL || ops->tx == NULL) {
                ret = ESP_ERR_INVALID_ARG;
            } else {
                ret = ops->tx(parsed.command, parsed.data, parsed.data_len, user_ctx);
            }
        }

        slashvibe_display_raw_command_emit_raw(name, &parsed, ret, io, user_ctx);
        return ret;
    }

    if(strncmp(arg, "READ ", 5) == 0) {
        uint8_t data[16] = {0};
        slashvibe_hex_rx_command_t parsed;
        esp_err_t ret = slashvibe_hex_parse_rx_command(arg + 5, &parsed);
        if(ret == ESP_OK) {
            if(ops == NULL || ops->rx == NULL) {
                ret = ESP_ERR_INVALID_ARG;
            } else {
                ret = ops->rx(parsed.command, data, parsed.data_len, user_ctx);
            }
        }

        slashvibe_display_raw_command_emit_read(name, &parsed, data, ret, io, user_ctx);
        return ret;
    }

    return slashvibe_display_raw_command_unknown(name, arg, io, user_ctx);
}
