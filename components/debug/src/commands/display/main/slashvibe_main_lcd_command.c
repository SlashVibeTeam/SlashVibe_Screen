#include "slashvibe_main_lcd_command.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "slashvibe_command_parse.h"
#include "slashvibe_main_lcd_command_output.h"
#include "slashvibe_settings_brightness.h"

static esp_err_t main_lcd_command_bool_arg(const char *arg,
                                           const char *prefix,
                                           bool *enabled)
{
    const char *value = slashvibe_command_prefixed_value(arg, prefix);
    if(value != NULL && slashvibe_command_parse_bool(value, enabled)) {
        return ESP_OK;
    }
    return ESP_ERR_INVALID_ARG;
}

static const char *brightness_status_name(sv_settings_sync_status_t status)
{
    switch(status) {
    case SV_SETTINGS_SYNC_OK: return "ok";
    case SV_SETTINGS_SYNC_INVALID_REQUEST: return "invalid_request";
    case SV_SETTINGS_SYNC_UNSUPPORTED_COMMAND: return "unsupported_command";
    case SV_SETTINGS_SYNC_UNSUPPORTED_SCHEMA: return "unsupported_schema";
    case SV_SETTINGS_SYNC_UNKNOWN_FIELD: return "unknown_field";
    case SV_SETTINGS_SYNC_UNSUPPORTED_FIELD: return "unsupported_field";
    case SV_SETTINGS_SYNC_INVALID_VALUE: return "invalid_value";
    case SV_SETTINGS_SYNC_REVISION_CONFLICT: return "revision_conflict";
    case SV_SETTINGS_SYNC_APPLY_FAILED: return "apply_failed";
    case SV_SETTINGS_SYNC_PERSIST_FAILED: return "persist_failed";
    case SV_SETTINGS_SYNC_REQUEST_ID_REUSED: return "request_id_reused";
    case SV_SETTINGS_SYNC_BUSY: return "busy";
    default: return "unknown";
    }
}

static esp_err_t emit_brightness_result(
    const char *requested,
    const slashvibe_main_lcd_brightness_result_t *result,
    const slashvibe_main_lcd_command_io_t *io,
    void *user_ctx)
{
    char line[256];
    if(result == NULL) {
        snprintf(line, sizeof(line),
                 "SVDBG:MAIN BRIGHTNESS requested=%s status=invalid_value",
                 requested != NULL && *requested != '\0' ? requested : "-");
    } else {
        snprintf(line, sizeof(line),
                 "SVDBG:MAIN BRIGHTNESS requested=%s status=%s actual=%d committed=%u revision=%lu",
                 requested,
                 brightness_status_name(result->status),
                 result->actual_percent,
                 (unsigned)result->committed_percent,
                 (unsigned long)result->revision);
    }
    slashvibe_main_lcd_command_emit(io, user_ctx, line);
    return ESP_OK;
}

esp_err_t slashvibe_main_lcd_command_handle(const char *arg,
                                            const slashvibe_main_lcd_command_io_t *io,
                                            const slashvibe_main_lcd_command_ops_t *ops,
                                            void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strcmp(arg, "STATUS") == 0) {
        return slashvibe_main_lcd_command_emit_status("STATUS",
                                                      ops != NULL ? ops->format_status : NULL,
                                                      io,
                                                      user_ctx);
    }
    if(strcmp(arg, "DSI") == 0) {
        return slashvibe_main_lcd_command_emit_status("DSI",
                                                      ops != NULL ? ops->format_dsi_status : NULL,
                                                      io,
                                                      user_ctx);
    }

    bool enabled = false;
    if(slashvibe_command_prefixed_value(arg, "BL ") != NULL) {
        if(main_lcd_command_bool_arg(arg, "BL ", &enabled) != ESP_OK) {
            return slashvibe_main_lcd_command_unknown(arg, io, user_ctx);
        }
        if(ops == NULL || ops->set_backlight == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_backlight(enabled, user_ctx);
        return slashvibe_main_lcd_command_emit_ret("BL", enabled ? "1" : "0", ret, io, user_ctx);
    }
    if(strcmp(arg, "BRIGHTNESS") == 0 ||
       slashvibe_command_prefixed_value(arg, "BRIGHTNESS ") != NULL) {
        const char *value = strcmp(arg, "BRIGHTNESS") == 0 ? "" :
            slashvibe_command_prefixed_value(arg, "BRIGHTNESS ");
        char *end = NULL;
        long parsed = strtol(value, &end, 10);
        if(end == value || *end != '\0' ||
           parsed < SV_SETTINGS_BRIGHTNESS_MIN_PERCENT ||
           parsed > SV_SETTINGS_BRIGHTNESS_MAX_PERCENT ||
           ops == NULL || ops->set_brightness == NULL) {
            return emit_brightness_result(value, NULL, io, user_ctx);
        }
        slashvibe_main_lcd_brightness_result_t result = {0};
        ops->set_brightness((int)parsed, &result, user_ctx);
        return emit_brightness_result(value, &result, io, user_ctx);
    }
    if(slashvibe_command_prefixed_value(arg, "RST ") != NULL) {
        if(main_lcd_command_bool_arg(arg, "RST ", &enabled) != ESP_OK) {
            return slashvibe_main_lcd_command_unknown(arg, io, user_ctx);
        }
        if(ops == NULL || ops->set_reset == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_reset(enabled, user_ctx);
        return slashvibe_main_lcd_command_emit_ret("RST", enabled ? "1" : "0", ret, io, user_ctx);
    }
    if(slashvibe_command_prefixed_value(arg, "DISP ") != NULL) {
        if(main_lcd_command_bool_arg(arg, "DISP ", &enabled) != ESP_OK) {
            return slashvibe_main_lcd_command_unknown(arg, io, user_ctx);
        }
        if(ops == NULL || ops->set_display_on == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_display_on(enabled, user_ctx);
        return slashvibe_main_lcd_command_emit_ret("DISP", enabled ? "ON" : "OFF", ret, io, user_ctx);
    }
    if(strcmp(arg, "KICK") == 0) {
        if(ops == NULL || ops->kick == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->kick(user_ctx);
        return slashvibe_main_lcd_command_emit_ret("KICK", NULL, ret, io, user_ctx);
    }
    if(strncmp(arg, "PATTERN ", 8) == 0) {
        const char *value = arg + 8;
        if(ops == NULL || ops->draw_pattern == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->draw_pattern(value, user_ctx);
        return slashvibe_main_lcd_command_emit_ret("PATTERN", value, ret, io, user_ctx);
    }
    if(slashvibe_command_prefixed_value(arg, "TEST ") != NULL) {
        if(main_lcd_command_bool_arg(arg, "TEST ", &enabled) != ESP_OK) {
            return slashvibe_main_lcd_command_unknown(arg, io, user_ctx);
        }
        if(ops == NULL || ops->set_self_test == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_self_test(enabled, user_ctx);
        return slashvibe_main_lcd_command_emit_ret("TEST", enabled ? "ON" : "OFF", ret, io, user_ctx);
    }
    if(strncmp(arg, "DPI ", 4) == 0) {
        const char *value = arg + 4;
        if(ops == NULL || ops->set_dpi_pattern == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_dpi_pattern(value, user_ctx);
        return slashvibe_main_lcd_command_emit_ret("DPI", value, ret, io, user_ctx);
    }
    if(strncmp(arg, "CLK ", 4) == 0) {
        const char *value = arg + 4;
        if(ops == NULL || ops->set_clock_lane == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_clock_lane(value, user_ctx);
        return slashvibe_main_lcd_command_emit_ret("CLK", value, ret, io, user_ctx);
    }

    return slashvibe_main_lcd_command_unknown(arg, io, user_ctx);
}
