#include "bsp/board_led.h"

#include <stddef.h>

#include "driver/gpio.h"
#include "sdkconfig.h"

#ifndef CONFIG_SLASHVIBE_BOARD_LED_GPIO
#define CONFIG_SLASHVIBE_BOARD_LED_GPIO (-1)
#endif

#if CONFIG_SLASHVIBE_BOARD_LED_ACTIVE_LOW
#define BOARD_LED_ACTIVE_LOW true
#else
#define BOARD_LED_ACTIVE_LOW false
#endif

#if CONFIG_SLASHVIBE_BOARD_LED_GPIO >= 0
#define BOARD_LED_GPIO ((gpio_num_t)CONFIG_SLASHVIBE_BOARD_LED_GPIO)

static bool s_init_attempted;
static esp_err_t s_init_result = ESP_ERR_INVALID_STATE;

static unsigned board_led_level(bool enabled)
{
    return enabled != BOARD_LED_ACTIVE_LOW ? 1U : 0U;
}
#endif

esp_err_t board_led_init(void)
{
#if CONFIG_SLASHVIBE_BOARD_LED_GPIO < 0
    return ESP_ERR_NOT_SUPPORTED;
#else
    if(s_init_attempted) {
        return s_init_result;
    }
    s_init_attempted = true;
    if(!GPIO_IS_VALID_OUTPUT_GPIO(BOARD_LED_GPIO)) {
        s_init_result = ESP_ERR_INVALID_ARG;
        return s_init_result;
    }

    /* Preload the shutdown level before enabling output to avoid flashing when the low-effective LED is initialized. */
    s_init_result = gpio_set_level(BOARD_LED_GPIO, board_led_level(false));
    if(s_init_result != ESP_OK) {
        return s_init_result;
    }
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << BOARD_LED_GPIO,
        /* The input ensures the STATUS read pin level, rather than returning to the software cache. */
        .mode = GPIO_MODE_INPUT_OUTPUT,
        .pull_up_en = BOARD_LED_ACTIVE_LOW ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = BOARD_LED_ACTIVE_LOW ? GPIO_PULLDOWN_DISABLE : GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    s_init_result = gpio_config(&config);
    return s_init_result;
#endif
}

esp_err_t board_led_set_enabled(bool enabled)
{
#if CONFIG_SLASHVIBE_BOARD_LED_GPIO < 0
    (void)enabled;
    return ESP_ERR_NOT_SUPPORTED;
#else
    if(s_init_result != ESP_OK) {
        return s_init_result;
    }
    return gpio_set_level(BOARD_LED_GPIO, board_led_level(enabled));
#endif
}

esp_err_t board_led_get_status(board_led_status_t *status)
{
    if(status == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *status = (board_led_status_t) {
        .supported = CONFIG_SLASHVIBE_BOARD_LED_GPIO >= 0,
        .gpio = CONFIG_SLASHVIBE_BOARD_LED_GPIO,
        .active_low = BOARD_LED_ACTIVE_LOW,
    };
#if CONFIG_SLASHVIBE_BOARD_LED_GPIO < 0
    return ESP_ERR_NOT_SUPPORTED;
#else
    if(s_init_result != ESP_OK) {
        return s_init_result;
    }
    status->enabled = (gpio_get_level(BOARD_LED_GPIO) != 0) != BOARD_LED_ACTIVE_LOW;
    return ESP_OK;
#endif
}
