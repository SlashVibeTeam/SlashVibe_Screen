/* The license file for the V6 display module is located in the parent directory. */
#include <assert.h>
#include "bsp/display.h"
#include "esp_log.h"
#include "esp_lcd_panel_ops.h"

static const char *TAG = "bsp_lvgl";
static esp_lcd_panel_handle_t panel_handle;
static esp_lcd_panel_io_handle_t io_handle;

// Bit number used to represent command and parameter
static lv_display_t *bsp_display_lcd_init(const bsp_display_cfg_t *cfg)
{
    assert(cfg != NULL);
    const bsp_display_config_t *display_config = bsp_display_v6_profile();
    esp_err_t display_ret = bsp_display_new(display_config, &panel_handle, &io_handle);
    if(display_ret != ESP_OK) {
        ESP_LOGE(TAG, "LCD initialization failed closed: %s", esp_err_to_name(display_ret));
        return NULL;
    }

    /* Add LCD screen */
    ESP_LOGD(TAG, "Add LCD screen");
    esp_lv_adapter_display_config_t disp_cfg = {
        .panel = panel_handle,
        .panel_io = io_handle,
        .profile = {
            .interface = ESP_LV_ADAPTER_PANEL_IF_MIPI_DSI,
            .rotation = cfg->rotation,
            .hor_res = BSP_LCD_H_RES,
            .ver_res = BSP_LCD_V_RES,
            .buffer_height = BSP_LCD_DRAW_BUFF_SIZE / BSP_LCD_H_RES,
            .use_psram = true,
            .enable_ppa_accel = false,
            .require_double_buffer = false,
        },
        .tear_avoid_mode = cfg->tear_avoid_mode,
    };

    lv_display_t *disp = esp_lv_adapter_register_display(&disp_cfg);
    if (!disp)
    {
        return NULL;
    }

    return disp;
}

lv_display_t *bsp_display_start(void)
{
    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = ESP_LV_ADAPTER_ROTATE_0,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_TRIPLE_PARTIAL,
    };
    return bsp_display_start_with_config(&cfg);
}

lv_display_t *bsp_display_start_with_config(bsp_display_cfg_t *cfg)
{
    lv_display_t *disp;

    assert(cfg != NULL);
    esp_err_t adapter_ret = esp_lv_adapter_init(&cfg->lv_adapter_cfg);
    if(adapter_ret != ESP_OK) {
        ESP_LOGE(TAG, "LVGL adapter initialization failed closed: %s", esp_err_to_name(adapter_ret));
        return NULL;
    }
    bsp_diag_log("BSP: LVGL adapter init ok");

    disp = bsp_display_lcd_init(cfg);
    if(!disp) {
        ESP_LOGE(TAG, "LCD display unavailable; keeping USB maintenance available");
        return NULL;
    }
    bsp_diag_log("BSP: LCD init returned display");

    bsp_diag_log("BSP: LVGL adapter start begin");
    esp_err_t start_ret = esp_lv_adapter_start();
    if(start_ret != ESP_OK) {
        ESP_LOGE(TAG, "LVGL adapter start failed: %s", esp_err_to_name(start_ret));
        bsp_diag_log("BSP: LVGL adapter start failed");
        return NULL;
    }
    bsp_diag_log("BSP: LVGL adapter started");

    return disp;
}

esp_err_t bsp_display_lock(uint32_t timeout_ms)
{
    return esp_lv_adapter_lock(timeout_ms);
}

void bsp_display_unlock(void)
{
    esp_lv_adapter_unlock();
}

esp_err_t bsp_display_prepare_restart(void)
{
    esp_err_t blank = bsp_display_backlight_gpio_prepare(false);
    if(blank == ESP_OK) blank = bsp_display_backlight_gpio_write(false);
    esp_lcd_panel_handle_t panel = bsp_display_get_panel_handle();
    if(!panel) return blank;
    esp_err_t lock = bsp_display_lock(250);
    if(lock != ESP_OK) return blank != ESP_OK ? blank : lock;
    esp_err_t stopped = esp_lcd_panel_disp_on_off(panel, false);
    bsp_display_unlock();
    return blank != ESP_OK ? blank : stopped;
}
