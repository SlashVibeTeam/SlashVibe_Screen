#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Maintain a diagnostic entry; the native panel, GPIO, and DSI operations are coordinated and executed serially by the maintenance caller.
 * The BSP final arbitration port is occupied and cannot be preempted for normal UI operations. Maintenance operations are serialized, and a return of NOT_FINISHED is required during busy periods.
 * The status formatting returns "busy=1 last=ESP_ERR_NOT_FINISHED", and the caller will read it again later.
 * After the pattern timeout, the buffer will be retained until the completion notification, and will not be submitted further or recycled in advance. */
esp_err_t main_lcd_debug_start_internal_pattern(void);
esp_err_t main_lcd_debug_start_profile(const char *profile);
esp_err_t main_lcd_debug_backlight_set(bool on);
esp_err_t main_lcd_debug_reset_set(bool high);
esp_err_t main_lcd_debug_display_on(bool on);
esp_err_t main_lcd_debug_tx_cmd(uint8_t cmd, const uint8_t *data, size_t data_len);
esp_err_t main_lcd_debug_rx_cmd(uint8_t cmd, uint8_t *data, size_t data_len);
esp_err_t main_lcd_debug_kick(void);
esp_err_t main_lcd_debug_draw_pattern(const char *name);
esp_err_t main_lcd_debug_self_test(bool enable);
esp_err_t main_lcd_debug_dpi_pattern(const char *name);
esp_err_t main_lcd_debug_set_video_mode(const char *name);
esp_err_t main_lcd_debug_stream_set(bool on);
esp_err_t main_lcd_debug_clock_lane_set(const char *state);
void main_lcd_debug_format_status(char *buf, size_t buf_size);
void main_lcd_debug_format_dsi_status(char *buf, size_t buf_size);

#ifdef __cplusplus
}
#endif
