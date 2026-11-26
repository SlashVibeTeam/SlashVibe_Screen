#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned long command_value;
    uint8_t command;
    uint8_t data[16];
    size_t data_len;
} slashvibe_hex_tx_command_t;

typedef struct {
    unsigned long command_value;
    uint8_t command;
    size_t data_len;
} slashvibe_hex_rx_command_t;

esp_err_t slashvibe_hex_parse_tx_command(const char *text,
                                         slashvibe_hex_tx_command_t *out);

esp_err_t slashvibe_hex_parse_rx_command(const char *text,
                                         slashvibe_hex_rx_command_t *out);

void slashvibe_hex_format_bytes(const uint8_t *data,
                                size_t data_len,
                                char *out,
                                size_t out_size);

#ifdef __cplusplus
}
#endif
