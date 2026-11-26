#include "slashvibe_lcd_gpio_command.h"

#include <string.h>

#include "slashvibe_lcd_gpio_command_output.h"

static esp_err_t lcd_gpio_command_set(const char *name,
                                      const char *arg,
                                      const char *value,
                                      slashvibe_lcd_gpio_command_set_cb_t set,
                                      const slashvibe_lcd_gpio_command_io_t *io,
                                      void *user_ctx)
{
    bool high = false;
    if(strcmp(value, "1") == 0) {
        high = true;
    } else if(strcmp(value, "0") == 0) {
        high = false;
    } else {
        return slashvibe_lcd_gpio_command_unknown(arg, io, user_ctx);
    }

    if(set == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = set(high, user_ctx);
    slashvibe_lcd_gpio_command_emit_result(name, high, ret, io, user_ctx);
    return ESP_OK;
}

esp_err_t slashvibe_lcd_gpio_command_handle(const char *arg,
                                            const slashvibe_lcd_gpio_command_io_t *io,
                                            const slashvibe_lcd_gpio_command_ops_t *ops,
                                            void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strncmp(arg, "BL ", 3) == 0) {
        return lcd_gpio_command_set("BL",
                                    arg,
                                    arg + 3,
                                    ops != NULL ? ops->set_backlight : NULL,
                                    io,
                                    user_ctx);
    }
    if(strncmp(arg, "RST ", 4) == 0) {
        return lcd_gpio_command_set("RST",
                                    arg,
                                    arg + 4,
                                    ops != NULL ? ops->set_reset : NULL,
                                    io,
                                    user_ctx);
    }

    return slashvibe_lcd_gpio_command_unknown(arg, io, user_ctx);
}
