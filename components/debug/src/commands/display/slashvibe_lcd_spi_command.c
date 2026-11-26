#include "slashvibe_lcd_spi_command.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "slashvibe_lcd_spi_command_output.h"

esp_err_t slashvibe_lcd_spi_parse_hz(const char *arg, uint32_t *out_hz)
{
    if(out_hz == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out_hz = 0;

    if(arg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    while(*arg == ' ') {
        arg++;
    }
    if(*arg == '\0' || *arg == '-') {
        return ESP_ERR_INVALID_ARG;
    }

    errno = 0;
    char *endptr = NULL;
    unsigned long value = strtoul(arg, &endptr, 10);
    if(errno != 0 || endptr == arg || endptr == NULL || *endptr != '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    if(value > UINT32_MAX) {
        return ESP_ERR_INVALID_ARG;
    }

    *out_hz = (uint32_t)value;
    return ESP_OK;
}

esp_err_t slashvibe_lcd_spi_command_handle(const char *arg,
                                           const slashvibe_lcd_spi_command_io_t *io,
                                           const slashvibe_lcd_spi_command_ops_t *ops,
                                           void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strncmp(arg, "SPIHZ ", 6) != 0) {
        return slashvibe_lcd_spi_command_unknown(arg, io, user_ctx);
    }

    uint32_t hz = 0;
    esp_err_t ret = slashvibe_lcd_spi_parse_hz(arg + 6, &hz);
    if(ret == ESP_OK) {
        if(ops == NULL || ops->set_hz == NULL) {
            ret = ESP_ERR_INVALID_ARG;
        } else {
            ret = ops->set_hz(hz, user_ctx);
        }
    }

    slashvibe_lcd_spi_command_emit_result(hz, ret, io, user_ctx);
    return ret;
}
