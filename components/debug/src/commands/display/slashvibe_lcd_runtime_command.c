#include "slashvibe_lcd_runtime_command.h"

#include <string.h>

#include "slashvibe_command_parse.h"
#include "slashvibe_lcd_runtime_command_output.h"

static esp_err_t lcd_runtime_command_bool_arg(const char *arg,
                                              const char *prefix,
                                              bool *enabled)
{
    const char *value = slashvibe_command_prefixed_value(arg, prefix);
    if(value != NULL && slashvibe_command_parse_bool(value, enabled)) {
        return ESP_OK;
    }
    return ESP_ERR_INVALID_ARG;
}

esp_err_t slashvibe_lcd_runtime_command_handle(const char *arg,
                                               const slashvibe_lcd_runtime_command_io_t *io,
                                               const slashvibe_lcd_runtime_command_ops_t *ops,
                                               void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strncmp(arg, "INIT ", 5) == 0) {
        const char *value = arg + 5;
        if(ops == NULL || ops->set_init_profile == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_init_profile(value, user_ctx);
        return slashvibe_lcd_runtime_command_emit_ret("INIT", value, ret, io, user_ctx);
    }
    if(strcmp(arg, "WALK START") == 0) {
        if(ops == NULL || ops->signal_walk_start == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->signal_walk_start(user_ctx);
        return slashvibe_lcd_runtime_command_emit_ret("WALK START", NULL, ret, io, user_ctx);
    }
    if(strcmp(arg, "WALK STOP") == 0) {
        if(ops == NULL || ops->signal_walk_stop == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->signal_walk_stop(user_ctx);
        return slashvibe_lcd_runtime_command_emit_ret("WALK STOP", NULL, ret, io, user_ctx);
    }
    if(strncmp(arg, "PATTERN ", 8) == 0) {
        const char *value = arg + 8;
        if(ops == NULL || ops->set_pattern == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_pattern(value, user_ctx);
        return slashvibe_lcd_runtime_command_emit_ret("PATTERN", value, ret, io, user_ctx);
    }
    if(strcmp(arg, "RESET") == 0) {
        slashvibe_lcd_runtime_command_emit(io, user_ctx, "SVDBG:LCD RESET ESP_ERR_NOT_SUPPORTED");
        return ESP_ERR_NOT_SUPPORTED;
    }

    bool enabled = false;
    if(slashvibe_command_prefixed_value(arg, "DISP ") != NULL) {
        if(lcd_runtime_command_bool_arg(arg, "DISP ", &enabled) != ESP_OK) {
            return slashvibe_lcd_runtime_command_unknown(arg, io, user_ctx);
        }
        if(ops == NULL || ops->set_display_on == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_display_on(enabled, user_ctx);
        return slashvibe_lcd_runtime_command_emit_ret("DISP", enabled ? "ON" : "OFF", ret, io, user_ctx);
    }
    if(slashvibe_command_prefixed_value(arg, "INVERT ") != NULL) {
        if(lcd_runtime_command_bool_arg(arg, "INVERT ", &enabled) != ESP_OK) {
            return slashvibe_lcd_runtime_command_unknown(arg, io, user_ctx);
        }
        if(ops == NULL || ops->set_invert == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_invert(enabled, user_ctx);
        return slashvibe_lcd_runtime_command_emit_ret("INVERT", enabled ? "ON" : "OFF", ret, io, user_ctx);
    }
    if(strcmp(arg, "KICK") == 0) {
        if(ops == NULL || ops->kick == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->kick(user_ctx);
        return slashvibe_lcd_runtime_command_emit_ret("KICK", NULL, ret, io, user_ctx);
    }
    if(strcmp(arg, "PINS") == 0) {
        return slashvibe_lcd_runtime_command_emit_pins(ops != NULL ? ops->format_pins : NULL,
                                                       io,
                                                       user_ctx);
    }

    return slashvibe_lcd_runtime_command_unknown(arg, io, user_ctx);
}
