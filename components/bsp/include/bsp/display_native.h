#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "esp_lcd_types.h"
#include "esp_lcd_mipi_dsi.h"

#define BSP_LCD_BACKLIGHT     ((gpio_num_t)CONFIG_SLASHVIBE_MAIN_LCD_BL_GPIO)
#if CONFIG_SLASHVIBE_MAIN_LCD_BL_EN_GPIO < 0
#define BSP_LCD_BACKLIGHT_ENABLE (GPIO_NUM_NC)
#define BSP_LCD_BACKLIGHT_ENABLE_CONFIGURED 0
#else
#define BSP_LCD_BACKLIGHT_ENABLE ((gpio_num_t)CONFIG_SLASHVIBE_MAIN_LCD_BL_EN_GPIO)
#define BSP_LCD_BACKLIGHT_ENABLE_CONFIGURED 1
#endif
#if CONFIG_SLASHVIBE_MAIN_LCD_RST_PROTECT_SHORT_TO_GND
#define BSP_LCD_RST           (GPIO_NUM_NC)
#else
#define BSP_LCD_RST           ((gpio_num_t)CONFIG_SLASHVIBE_MAIN_LCD_RST_GPIO)
#endif

/* LCD color formats */
#define ESP_LCD_COLOR_FORMAT_RGB565    (1)
#define ESP_LCD_COLOR_FORMAT_RGB888    (2)

/* LCD display color format */
#if CONFIG_BSP_LCD_COLOR_FORMAT_RGB888
#define BSP_LCD_COLOR_FORMAT        (ESP_LCD_COLOR_FORMAT_RGB888)
#else
#define BSP_LCD_COLOR_FORMAT        (ESP_LCD_COLOR_FORMAT_RGB565)
#endif
/* LCD display color bytes endianess */
#define BSP_LCD_BIGENDIAN           (0)
/* LCD display color bits */
#define BSP_LCD_BITS_PER_PIXEL      (16)
/* LCD display color space */
#define BSP_LCD_COLOR_SPACE         (ESP_LCD_COLOR_SPACE_RGB)

#define BSP_LCD_H_RES              (480)
#define BSP_LCD_V_RES              (800)
#define BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS (400)

#define BSP_LCD_MIPI_DSI_LANE_NUM          (2)    // 2 data lanes
#define BSP_MIPI_DSI_PHY_PWR_LDO_CHAN       CONFIG_SLASHVIBE_MAIN_LCD_DSI_LDO_CHAN
#define BSP_MIPI_DSI_PHY_PWR_LDO_VOLTAGE_MV (2500)


/**
 * @brief BSP display configuration structure
 *
 */
typedef struct {
    float dpi_clock_freq_mhz;
    uint16_t lane_bit_rate_mbps;
    uint8_t lane_num;
    uint16_t hsync_back_porch;
    uint16_t hsync_pulse_width;
    uint16_t hsync_front_porch;
    uint16_t vsync_back_porch;
    uint16_t vsync_pulse_width;
    uint16_t vsync_front_porch;
    uint8_t bits_per_pixel;
    uint8_t init_variant;
    lcd_color_rgb_pixel_format_t pixel_format;
    lcd_color_format_t in_color_format;
    lcd_color_format_t out_color_format;
    bool disable_lp;
    bool use_full_power_sequence;
    uint8_t frame_buffer_count; /* 0 keeps the normal firmware SDK default. */
} bsp_display_config_t;

/**
 * @brief BSP display return handles
 *
 */
typedef struct {
    esp_lcd_dsi_bus_handle_t    mipi_dsi_bus;  /*!< MIPI DSI bus handle */
    esp_lcd_panel_io_handle_t   io;            /*!< ESP LCD IO handle */
    esp_lcd_panel_handle_t      panel;         /*!< ESP LCD panel (color) handle */
    esp_lcd_panel_handle_t      control;       /*!< ESP LCD panel (control) handle */
} bsp_lcd_handles_t;


#ifdef __cplusplus
extern "C" {
#endif
/* Native panel and backlight interfaces. The port lives for the lifetime of the device.
 * The driver manages the port for normal use and diagnostics, and publishes handles after successful creation.
 * On failure, clean up the panel, IO, and bus in reverse order. Keep PHY power for retries.
 * If cleanup fails, retain the remaining resources and reject new creation requests. */
esp_err_t bsp_display_new(const bsp_display_config_t *config, esp_lcd_panel_handle_t *panel, esp_lcd_panel_io_handle_t *io);
esp_err_t bsp_display_new_with_handles(const bsp_display_config_t *config, bsp_lcd_handles_t *handles);
/* Observe the normal display instance without borrowing diagnostic handles. */
esp_lcd_panel_handle_t bsp_display_get_panel_handle(void);
/* Any task may read the static profile without blocking. It lives for the entire application. */
const bsp_display_config_t *bsp_display_boe_3_97_profile(void);
/* Keep the existing entry point for V6 applications. */
const bsp_display_config_t *bsp_display_v6_profile(void);
/* Start layer serial binding; the same entry can be retried, and the panel binding does not change after creation. */
esp_err_t bsp_display_set_diag_callback(void (*callback)(const char *));
void bsp_diag_log(const char *message);
/* In the startup/diagnostics phase, the platform owner serially calls GPIO; after prepare, it is executed.
 * Only readback determines whether to enable the GPIO input, without changing the pins and levels. The normal UI uses the PWM brightness interface.
 * Turn off will try to lower the backlight and optional enable pins, returning to the first error; reset protection is enabled and rejects any attempt to drive a reset. */
esp_err_t bsp_display_backlight_gpio_prepare(bool readback);
esp_err_t bsp_display_backlight_gpio_write(bool on);
esp_err_t bsp_display_reset_gpio_set(bool high);
esp_err_t bsp_display_probe_gpio_prepare(void);
esp_err_t bsp_display_probe_gpio_write(bool high);
esp_err_t bsp_display_brightness_init(void);
esp_err_t bsp_display_brightness_deinit(void);
esp_err_t bsp_display_brightness_set(int percent);
int bsp_display_brightness_get(void);
esp_err_t bsp_display_backlight_off(void);
esp_err_t bsp_display_backlight_on(void);
#ifdef __cplusplus
}
#endif
