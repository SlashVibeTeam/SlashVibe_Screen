#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "slashvibe_settings_sync.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_main_lcd_command_emit_cb_t)(const char *line, void *user_ctx);
typedef esp_err_t (*slashvibe_main_lcd_command_bool_cb_t)(bool enabled, void *user_ctx);
typedef esp_err_t (*slashvibe_main_lcd_command_int_cb_t)(int value, void *user_ctx);
typedef esp_err_t (*slashvibe_main_lcd_command_action_cb_t)(void *user_ctx);
typedef esp_err_t (*slashvibe_main_lcd_command_text_cb_t)(const char *value, void *user_ctx);
typedef void (*slashvibe_main_lcd_command_format_cb_t)(char *buf, size_t buf_size, void *user_ctx);

typedef struct {
    sv_settings_sync_status_t status;
    int actual_percent;
    uint8_t committed_percent;
    uint32_t revision;
} slashvibe_main_lcd_brightness_result_t;

typedef void (*slashvibe_main_lcd_command_brightness_cb_t)(
    int value,
    slashvibe_main_lcd_brightness_result_t *result,
    void *user_ctx);

typedef struct {
    slashvibe_main_lcd_command_emit_cb_t emit;
} slashvibe_main_lcd_command_io_t;

typedef struct {
    slashvibe_main_lcd_command_format_cb_t format_status;
    slashvibe_main_lcd_command_format_cb_t format_dsi_status;
    slashvibe_main_lcd_command_bool_cb_t set_backlight;
    slashvibe_main_lcd_command_brightness_cb_t set_brightness;
    slashvibe_main_lcd_command_bool_cb_t set_reset;
    slashvibe_main_lcd_command_bool_cb_t set_display_on;
    slashvibe_main_lcd_command_action_cb_t kick;
    slashvibe_main_lcd_command_text_cb_t draw_pattern;
    slashvibe_main_lcd_command_bool_cb_t set_self_test;
    slashvibe_main_lcd_command_text_cb_t set_dpi_pattern;
    slashvibe_main_lcd_command_text_cb_t set_clock_lane;
} slashvibe_main_lcd_command_ops_t;

esp_err_t slashvibe_main_lcd_command_handle(const char *arg,
                                            const slashvibe_main_lcd_command_io_t *io,
                                            const slashvibe_main_lcd_command_ops_t *ops,
                                            void *user_ctx);

#ifdef __cplusplus
}
#endif
