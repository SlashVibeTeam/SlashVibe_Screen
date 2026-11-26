#include "bsp/display_native.h"

static esp_err_t configure(uint64_t mask, bool readback)
{
    const gpio_config_t config = {
        .pin_bit_mask = mask,
        .mode = readback ? GPIO_MODE_INPUT_OUTPUT : GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    return gpio_config(&config);
}
esp_err_t bsp_display_backlight_gpio_prepare(bool readback)
{
    uint64_t mask = 1ULL << BSP_LCD_BACKLIGHT;
#if BSP_LCD_BACKLIGHT_ENABLE_CONFIGURED
    mask |= 1ULL << BSP_LCD_BACKLIGHT_ENABLE;
#endif
    return configure(mask, readback);
}
esp_err_t bsp_display_backlight_gpio_write(bool on)
{
    esp_err_t result = gpio_set_level(BSP_LCD_BACKLIGHT, on);
#if BSP_LCD_BACKLIGHT_ENABLE_CONFIGURED
    /* If the light turning on fails, the enabling process will not continue; when turning off the light, the second pin is still tried to be turned off. */
    if(result == ESP_OK || !on) {
        esp_err_t enabled = gpio_set_level(BSP_LCD_BACKLIGHT_ENABLE, on);
        if(result == ESP_OK) result = enabled;
    }
#endif
    return result;
}
esp_err_t bsp_display_reset_gpio_set(bool high)
{
#if CONFIG_SLASHVIBE_MAIN_LCD_RST_PROTECT_SHORT_TO_GND
    (void)high;
    return ESP_ERR_NOT_SUPPORTED;
#else
    esp_err_t result = configure(1ULL << BSP_LCD_RST, true);
    return result == ESP_OK ? gpio_set_level(BSP_LCD_RST, high) : result;
#endif
}
esp_err_t bsp_display_probe_gpio_prepare(void)
{
    uint64_t mask = 1ULL << BSP_LCD_BACKLIGHT;
#if !CONFIG_SLASHVIBE_MAIN_LCD_RST_PROTECT_SHORT_TO_GND
    mask |= 1ULL << BSP_LCD_RST;
#endif
    return configure(mask, false);
}
esp_err_t bsp_display_probe_gpio_write(bool high)
{
    esp_err_t result = ESP_OK;
#if !CONFIG_SLASHVIBE_MAIN_LCD_RST_PROTECT_SHORT_TO_GND
    result = gpio_set_level(BSP_LCD_RST, high);
#endif
    esp_err_t backlight = gpio_set_level(BSP_LCD_BACKLIGHT, high);
    return result != ESP_OK ? result : backlight;
}
