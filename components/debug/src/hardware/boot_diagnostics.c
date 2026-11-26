#include "sv_debug_boot.h"
#include "bsp/display_native.h"
#include "esp_lcd_panel_ops.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "usb_device_diag.h"

void sv_debug_boot_run_minimal_gpio_heartbeat(void)
{
#if CONFIG_SLASHVIBE_MINIMAL_GPIO_HEARTBEAT
    (void)bsp_display_probe_gpio_prepare();
    for(;;) {
        (void)bsp_display_probe_gpio_write(true);
        vTaskDelay(pdMS_TO_TICKS(1000));
        (void)bsp_display_probe_gpio_write(false);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
#endif
}
void sv_debug_boot_run_ota_first(void)
{
#if CONFIG_SLASHVIBE_OTA_FIRST_DIAG
    usb_device_diag_set_stage("ARCH: diag and OTA services running, displays idle");
    usb_device_diag_local("ARCH use SVDBG:HEALTH, SVOTA:STATUS, SVDBG:MAIN START");
    for(;;) vTaskDelay(pdMS_TO_TICKS(1000));
#endif
}
void sv_debug_boot_run_backlight_gpio(void)
{
#if CONFIG_SLASHVIBE_BACKLIGHT_GPIO_DIAGNOSTIC
    for(;;) {
        ESP_ERROR_CHECK(bsp_display_backlight_gpio_prepare(false));
        ESP_ERROR_CHECK(bsp_display_backlight_gpio_write(true));
        vTaskDelay(pdMS_TO_TICKS(500));
    }
#endif
}
void sv_debug_boot_run_heartbeat(void)
{
#if CONFIG_SLASHVIBE_BOOT_HEARTBEAT
    ESP_LOGI("board_boot", "ESP32-P4 heartbeat: toggling V6 main LCD GPIOs");
    ESP_ERROR_CHECK(bsp_display_probe_gpio_prepare());
    for(;;) {
        (void)bsp_display_probe_gpio_write(true);
        vTaskDelay(pdMS_TO_TICKS(500));
        (void)bsp_display_probe_gpio_write(false);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
#endif
}
void sv_debug_boot_run_internal_pattern(void)
{
#if CONFIG_SLASHVIBE_MAIN_LCD_INTERNAL_PATTERN_ONLY
    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_io_handle_t io = NULL;
    usb_device_diag_set_stage("MAIN: internal ST7701 pattern only");
    ESP_ERROR_CHECK(bsp_display_new(NULL, &panel, &io));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
    (void)bsp_display_backlight_on();
    usb_device_diag_set_stage("MAIN: internal ST7701 pattern submitted");
    for(;;) vTaskDelay(pdMS_TO_TICKS(1000));
#endif
}
