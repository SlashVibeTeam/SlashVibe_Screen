#include "small_spi_lcd.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include <stdio.h>

#if CONFIG_SLASHVIBE_SMALL_LCD_ENABLE
#error "V6 has no auxiliary LCD implementation"
#endif

/* V6 No auxiliary screens; retain the clearly unsupported results that have been published and maintained. */
static const char *TAG = "small_spi_lcd";

esp_err_t small_spi_lcd_start(void)
{
    ESP_LOGW(TAG, "small SPI LCD disabled by board profile");
    return ESP_ERR_NOT_SUPPORTED;
}

bool small_spi_lcd_is_started(void)
{
    return false;
}

void small_spi_lcd_debug_format_pins(char *buf, size_t buf_size)
{
    if (!buf || buf_size == 0) {
        return;
    }
    snprintf(buf, buf_size, "enabled=0 board=%s", CONFIG_SLASHVIBE_BOARD_PROFILE_NAME);
}
