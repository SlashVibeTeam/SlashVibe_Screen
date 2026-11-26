#pragma once
#include "bsp/display_native.h"
#include "esp_lv_adapter.h"

#define BSP_LCD_PIXEL_CLOCK_MHZ (80)
#define BSP_LCD_DRAW_BUFF_SIZE (BSP_LCD_H_RES * CONFIG_BSP_LCD_DRAW_BUFFER_HEIGHT)
#define BSP_LCD_DRAW_BUFF_DOUBLE (0)

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    esp_lv_adapter_config_t lv_adapter_cfg;
    esp_lv_adapter_rotation_t rotation;
    esp_lv_adapter_tear_avoid_mode_t tear_avoid_mode;
} bsp_display_cfg_t;

/* For normal V6 firmware: initialize the adapter, create a native panel, register the display, and then start the unique LVGL worker.
 * Only the original initialization order and buffer configuration are retained; the backlight is explicitly set by the initiating layer. If there is a failure, NULL is returned.
 * The platform owner initiates the process serially; the application only uses the ready-to-use display instance and does not shut down the shared panel on its own.
 * Recovery uses display_native.h. This LVGL adaptation is not compiled. */
lv_display_t *bsp_display_start(void);
lv_display_t *bsp_display_start_with_config(bsp_display_cfg_t *cfg);
/* Only turn off the GPIO backlight before a normal firmware restart, and also turn off the created panels within the original display lock. */
esp_err_t bsp_display_prepare_restart(void);
/* Mutex locks cannot replace the ownership of UI tasks; object updates still need to be executed within the UI task. */
esp_err_t bsp_display_lock(uint32_t timeout_ms);
void bsp_display_unlock(void);
#ifdef __cplusplus
}
#endif
