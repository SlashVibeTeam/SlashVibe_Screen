#include "sv_debug_boot.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_lv_adapter_ui.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "usb_device_diag.h"
#define MAIN_LCD_BRINGUP_PATTERN CONFIG_SLASHVIBE_MAIN_LCD_BRINGUP_PATTERN

#if MAIN_LCD_BRINGUP_PATTERN
static struct { lv_obj_t *bars[5], *marker; int32_t hor, ver; } s_pattern;
static esp_err_t create_bringup_on_ui(const void *argument)
{
    (void)argument;
    lv_obj_t *screen = lv_screen_active();
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    static const lv_color_t colors[] = {
        LV_COLOR_MAKE(0xFF, 0x00, 0x00),
        LV_COLOR_MAKE(0x00, 0xFF, 0x00),
        LV_COLOR_MAKE(0x00, 0x00, 0xFF),
        LV_COLOR_MAKE(0xFF, 0xFF, 0xFF),
        LV_COLOR_MAKE(0x00, 0x00, 0x00),
    };
    s_pattern.hor = lv_display_get_horizontal_resolution(NULL);
    s_pattern.ver = lv_display_get_vertical_resolution(NULL);
    const int32_t hor = s_pattern.hor, ver = s_pattern.ver;
    const int32_t bar_count = 5;
    const int32_t bar_width = hor / bar_count;
    for(size_t i = 0; i < sizeof(colors) / sizeof(colors[0]); ++i) {
        lv_obj_t *bar = lv_obj_create(screen);
        if(!bar) return ESP_ERR_NO_MEM;
        lv_obj_remove_style_all(bar);
        lv_obj_set_style_bg_color(bar, colors[i], 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        const int32_t x = (int32_t)i * bar_width;
        const int32_t w = (i == (size_t)(bar_count - 1)) ? (hor - x) : bar_width;
        lv_obj_set_size(bar, w, ver);
        lv_obj_set_pos(bar, x, 0);
        s_pattern.bars[i] = bar;
    }

    const int32_t marker_size = (hor < ver ? hor : ver) / 8;
    lv_obj_t *marker = lv_obj_create(screen);
    if(!marker) return ESP_ERR_NO_MEM;
    s_pattern.marker = marker;
    lv_obj_remove_style_all(marker);
    lv_obj_set_style_bg_color(marker, lv_color_hex(0xFFD000), 0);
    lv_obj_set_style_bg_opa(marker, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(marker, lv_color_hex(0x000000), 0);
    lv_obj_set_style_border_width(marker, 4, 0);
    lv_obj_set_size(marker, marker_size, marker_size);
    lv_refr_now(NULL);
    return ESP_OK;
}
static esp_err_t tick_bringup_on_ui(const void *argument)
{
    const uint32_t tick = *(const uint32_t *)argument;
    const int32_t hor = s_pattern.hor, ver = s_pattern.ver;
    const int32_t marker_size = (hor < ver ? hor : ver) / 8;
    static const lv_color_t colors[] = {
        LV_COLOR_MAKE(0xFF, 0x00, 0x00),
        LV_COLOR_MAKE(0x00, 0xFF, 0x00),
        LV_COLOR_MAKE(0x00, 0x00, 0xFF),
        LV_COLOR_MAKE(0xFF, 0xFF, 0xFF),
        LV_COLOR_MAKE(0x00, 0x00, 0x00),
    };
    for(size_t i = 0; i < 5; ++i) {
        lv_obj_set_style_bg_color(s_pattern.bars[i], colors[(i + tick) % 5], 0);
    }
    const int32_t max_x = hor > marker_size ? hor - marker_size : 0;
    const int32_t max_y = ver > marker_size ? ver - marker_size : 0;
    lv_obj_set_pos(s_pattern.marker,
                   max_x ? (int32_t)((tick * 37U) % (uint32_t)max_x) : 0,
                   max_y ? (int32_t)((tick * 23U) % (uint32_t)max_y) : 0);
    lv_obj_move_foreground(s_pattern.marker);
    lv_refr_now(NULL);
    return ESP_OK;
}
#endif
esp_err_t sv_debug_display_bringup(void)
{
#if MAIN_LCD_BRINGUP_PATTERN
    usb_device_diag_set_stage("MAIN: draw LVGL dynamic bars");
    esp_err_t result = esp_lv_adapter_execute_ui(create_bringup_on_ui, NULL, 0, 20000U, NULL);
    if(result != ESP_OK) {
        usb_device_diag_local("MAIN dynamic bars create failed %s", esp_err_to_name(result));
        return result;
    }
    ESP_LOGI("main_display", "Main LCD dynamic bring-up pattern started, res=%ldx%ld",
             (long)s_pattern.hor, (long)s_pattern.ver);
    usb_device_diag_local("MAIN dynamic bars running res=%ldx%ld", (long)s_pattern.hor, (long)s_pattern.ver);
    for(uint32_t tick = 0;; ++tick) {
        result = esp_lv_adapter_execute_ui(tick_bringup_on_ui, &tick, sizeof(tick), 1000U, NULL);
        if(result != ESP_OK) {
            usb_device_diag_local("MAIN dynamic bars update failed %s", esp_err_to_name(result));
            return result;
        }
        if((tick % 16U) == 0U) {
            usb_device_diag_local("MAIN dynamic bars tick=%lu", (unsigned long)tick);
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
#endif
    return ESP_OK;
}
