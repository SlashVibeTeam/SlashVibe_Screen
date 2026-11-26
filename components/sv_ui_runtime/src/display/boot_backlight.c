#include "sv_ui_boot_backlight.h"
#include "bsp/display_native.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

esp_err_t sv_ui_boot_backlight_show(uint8_t target, uint8_t *initial)
{
    if(!initial || target > 100) return ESP_ERR_INVALID_ARG;
    *initial = target < 20U ? target : 20U;
    return bsp_display_brightness_set(*initial);
}
esp_err_t sv_ui_boot_backlight_fade(uint8_t initial, uint8_t target)
{
    if(initial > 100 || target > 100) return ESP_ERR_INVALID_ARG;
    esp_err_t first_error = ESP_OK;
    for(int level = (int)initial + 8; level < target; level += 8) {
        esp_err_t result = bsp_display_brightness_set(level);
        if(first_error == ESP_OK) first_error = result;
        vTaskDelay(pdMS_TO_TICKS(18));
    }
    esp_err_t result = bsp_display_brightness_set(target);
    return first_error != ESP_OK ? first_error : result;
}
