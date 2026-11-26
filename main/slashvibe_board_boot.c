#include "slashvibe_board_boot.h"
#include "bsp/display.h"
#include "sv_ui_boot_backlight.h"
#include "sv_debug_boot.h"
#include "esp_check.h"
#include "usb_device_diag.h"

esp_err_t sv_board_boot_main_lcd_backlight_set(bool on)
{
    esp_err_t result = bsp_display_backlight_gpio_prepare(false);
    return result == ESP_OK ? bsp_display_backlight_gpio_write(on) : result;
}
uint8_t sv_board_boot_main_lcd_backlight_show_boot(uint8_t target_percent)
{
    uint8_t initial = 0;
    esp_err_t result = sv_ui_boot_backlight_show(target_percent, &initial);
    if(result != ESP_OK) usb_device_diag_local("MAIN backlight component failed %s", esp_err_to_name(result));
    return initial;
}
void sv_board_boot_main_lcd_backlight_fade_from(uint8_t initial, uint8_t target)
{
    esp_err_t result = sv_ui_boot_backlight_fade(initial, target);
    if(result != ESP_OK) usb_device_diag_local("MAIN backlight component failed %s", esp_err_to_name(result));
}
void sv_board_boot_run_minimal_gpio_heartbeat(void) { sv_debug_boot_run_minimal_gpio_heartbeat(); }
void sv_board_boot_run_startup_diagnostics(void)
{
    sv_debug_boot_run_ota_first();
    sv_debug_boot_run_backlight_gpio();
    sv_debug_boot_run_heartbeat();
}
void sv_board_boot_prepare_main_lcd_for_runtime(void)
{
    ESP_ERROR_CHECK(sv_board_boot_main_lcd_backlight_set(false));
    sv_debug_boot_run_internal_pattern();
}
