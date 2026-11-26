#include "slashvibe_hex_command.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

esp_err_t slashvibe_hex_parse_tx_command(const char *text,
                                         slashvibe_hex_tx_command_t *out)
{
    if(out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if(text == NULL) {
        text = "";
    }

    memset(out, 0, sizeof(*out));

    char *endptr = NULL;
    unsigned long cmd_value = strtoul(text, &endptr, 16);
    out->command_value = cmd_value;
    out->command = (uint8_t)cmd_value;

    if(!endptr || cmd_value > 0xFF) {
        return ESP_ERR_INVALID_ARG;
    }

    while(*endptr == ' ') {
        endptr++;
    }

    if(*endptr == '\0') {
        return ESP_OK;
    }

    size_t hex_len = strlen(endptr);
    if((hex_len & 1U) != 0 || hex_len / 2U > sizeof(out->data)) {
        return ESP_ERR_INVALID_ARG;
    }

    for(size_t i = 0; i < hex_len / 2U; ++i) {
        char byte_text[3] = {endptr[i * 2], endptr[i * 2 + 1], '\0'};
        char *byte_end = NULL;
        unsigned long byte_value = strtoul(byte_text, &byte_end, 16);
        if(!byte_end || *byte_end != '\0' || byte_value > 0xFF) {
            return ESP_ERR_INVALID_ARG;
        }
        out->data[i] = (uint8_t)byte_value;
        out->data_len++;
    }

    return ESP_OK;
}

esp_err_t slashvibe_hex_parse_rx_command(const char *text,
                                         slashvibe_hex_rx_command_t *out)
{
    if(out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if(text == NULL) {
        text = "";
    }

    memset(out, 0, sizeof(*out));
    out->data_len = 1;

    char *endptr = NULL;
    unsigned long cmd_value = strtoul(text, &endptr, 16);
    out->command_value = cmd_value;
    out->command = (uint8_t)cmd_value;

    if(!endptr || cmd_value > 0xFF) {
        return ESP_ERR_INVALID_ARG;
    }

    while(*endptr == ' ') {
        endptr++;
    }

    if(*endptr != '\0') {
        unsigned long len_value = strtoul(endptr, &endptr, 0);
        if(len_value == 0 || len_value > 16) {
            return ESP_ERR_INVALID_SIZE;
        }
        out->data_len = (size_t)len_value;
    }

    return ESP_OK;
}

void slashvibe_hex_format_bytes(const uint8_t *data,
                                size_t data_len,
                                char *out,
                                size_t out_size)
{
    if(out == NULL || out_size == 0) {
        return;
    }
    out[0] = '\0';
    if(data == NULL) {
        return;
    }

    char *cursor = out;
    size_t remaining = out_size;
    for(size_t i = 0; i < data_len && remaining > 1; ++i) {
        int written = snprintf(cursor, remaining, "%s%02X", i ? " " : "", data[i]);
        if(written < 0 || (size_t)written >= remaining) {
            break;
        }
        cursor += written;
        remaining -= (size_t)written;
    }
}
