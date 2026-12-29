#pragma once

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef int esp_err_t;
enum { ESP_OK, ESP_ERR_INVALID_ARG, ESP_ERR_INVALID_STATE, ESP_ERR_NO_MEM };
int64_t esp_timer_get_time(void);

typedef bool portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED false
#define taskENTER_CRITICAL(lock) do { assert(!*(lock)); *(lock) = true; } while (0)
#define taskEXIT_CRITICAL(lock) do { assert(*(lock)); *(lock) = false; } while (0)

typedef void *esp_lcd_panel_handle_t;
#define bsp_display_get_panel_handle() NULL
#define bsp_display_lock(ms) ESP_OK
#define bsp_display_unlock() ((void)0)
#define esp_lcd_dpi_panel_set_pattern(panel, pattern) ESP_OK
#define esp_lcd_panel_disp_on_off(panel, on) ESP_OK

typedef int lv_obj_t, lv_display_t, lv_timer_t, lv_font_t;
lv_timer_t *lv_timer_create(void (*callback)(lv_timer_t *), uint32_t period_ms, void *context);
#define lv_display_get_default() NULL
#define lv_tick_get() ((uint32_t)(esp_timer_get_time() / 1000))
#define lv_tick_elaps(start) (lv_tick_get() - (start))
#define lv_refr_now(display) ((void)(display))
#define lv_layer_top() NULL
#define lv_screen_active() NULL
#define lv_obj_remove_style_all(obj) ((void)(obj))
#define lv_obj_set_style_bg_color(obj, color, selector) ((void)(obj))
#define lv_obj_set_style_bg_opa(obj, opacity, selector) ((void)(obj))
#define lv_obj_clear_flag(obj, flag) ((void)(obj))
#define lv_obj_is_valid(obj) ((obj) != NULL)
#define LV_FONT_DECLARE(name) extern const lv_font_t name
LV_FONT_DECLARE(lv_font_montserrat_28);
LV_FONT_DECLARE(lv_font_montserrat_20);
