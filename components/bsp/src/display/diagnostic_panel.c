#include "bsp/display_diagnostic.h"
#include "display_port.h"
#include "esp_check.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef CONFIG_BSP_LCD_DPI_BUFFER_NUMS
#define CONFIG_BSP_LCD_DPI_BUFFER_NUMS 1
#endif
typedef struct {
    uint8_t cmd;
    const uint8_t *data;
    size_t data_len;
    uint32_t delay_ms;
} main_lcd_debug_cmd_t;

#define MAIN_LCD_DEBUG_SELF_TEST_PATTERN 0

static const main_lcd_debug_cmd_t s_st7701_command_pattern_init[] = {
    {0xFF, (const uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x13}, 5, 0},
    {0xEF, (const uint8_t[]){0x08}, 1, 0},
    {0xFF, (const uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x10}, 5, 0},
    {0xC0, (const uint8_t[]){0x63, 0x00}, 2, 0},
    {0xC1, (const uint8_t[]){0x0C, 0x02}, 2, 0},
    {0xC2, (const uint8_t[]){0x01, 0x07}, 2, 0},
    {0xCC, (const uint8_t[]){0x10}, 1, 0},
    {0xB0, (const uint8_t[]){0xCD, 0x18, 0x1F, 0x0F, 0x13, 0x08, 0x09, 0x08, 0x08, 0x24, 0x03, 0x10, 0x0E, 0x21, 0x24, 0x0B}, 16, 0},
    {0xB1, (const uint8_t[]){0xC3, 0x0F, 0x18, 0x0B, 0x0F, 0x05, 0x09, 0x09, 0x08, 0x24, 0x06, 0x13, 0x13, 0x28, 0x2D, 0x15}, 16, 0},
    {0xFF, (const uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x11}, 5, 0},
    {0xB0, (const uint8_t[]){0x5D}, 1, 0},
    {0xB1, (const uint8_t[]){0x3F}, 1, 0},
    {0xB2, (const uint8_t[]){0x82}, 1, 0},
    {0xB3, (const uint8_t[]){0x80}, 1, 0},
    {0xB5, (const uint8_t[]){0x45}, 1, 0},
    {0xB7, (const uint8_t[]){0x85}, 1, 0},
    {0xB8, (const uint8_t[]){0x21}, 1, 0},
    {0xB9, (const uint8_t[]){0x10, 0x1F}, 2, 0},
    {0xBB, (const uint8_t[]){0x03}, 1, 0},
    {0xBC, (const uint8_t[]){0x3E}, 1, 0},
    {0xC1, (const uint8_t[]){0x78}, 1, 0},
    {0xC2, (const uint8_t[]){0x78}, 1, 0},
    {0xD0, (const uint8_t[]){0x88}, 1, 200},
    {0xE0, (const uint8_t[]){0x00, 0x00, 0x02}, 3, 0},
    {0xE1, (const uint8_t[]){0x04, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x20, 0x20}, 11, 0},
    {0xE2, (const uint8_t[]){0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 12, 0},
    {0xE3, (const uint8_t[]){0x00, 0x00, 0x33, 0x00}, 4, 0},
    {0xE4, (const uint8_t[]){0x22, 0x00}, 2, 0},
    {0xE5, (const uint8_t[]){0x04, 0x34, 0x9A, 0xA0, 0x06, 0x34, 0x9A, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 16, 0},
    {0xE6, (const uint8_t[]){0x00, 0x00, 0x33, 0x00}, 4, 0},
    {0xE7, (const uint8_t[]){0x22, 0x00}, 2, 0},
    {0xE8, (const uint8_t[]){0x05, 0x34, 0x9A, 0xA0, 0x07, 0x34, 0x9A, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 16, 0},
    {0xEB, (const uint8_t[]){0x02, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00}, 7, 0},
    {0xEC, (const uint8_t[]){0x00, 0x00}, 2, 0},
    {0xED, (const uint8_t[]){0xFA, 0x45, 0x0B, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xB0, 0x54, 0xAF}, 16, 0},
    {0xFF, (const uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x00}, 5, 200},
    {0x36, NULL, 0, 0},
    {0x11, NULL, 0, 200},
    {0x29, NULL, 0, 20},
#if MAIN_LCD_DEBUG_SELF_TEST_PATTERN
    {0xFF, (const uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x12}, 5, 0},
    {0xD1, (const uint8_t[]){0x81}, 1, 0},
    {0xD2, (const uint8_t[]){0x08}, 1, 0},
#endif
};

static const main_lcd_debug_cmd_t s_st7701_command_video_init[] = {
    {0xFF, (const uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x13}, 5, 0},
    {0xEF, (const uint8_t[]){0x08}, 1, 0},
    {0xFF, (const uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x10}, 5, 0},
    {0xC0, (const uint8_t[]){0x63, 0x00}, 2, 0},
    {0xC1, (const uint8_t[]){0x0C, 0x02}, 2, 0},
    {0xC2, (const uint8_t[]){0x01, 0x07}, 2, 0},
    {0xCC, (const uint8_t[]){0x10}, 1, 0},
    {0xB0, (const uint8_t[]){0xCD, 0x18, 0x1F, 0x0F, 0x13, 0x08, 0x09, 0x08, 0x08, 0x24, 0x03, 0x10, 0x0E, 0x21, 0x24, 0x0B}, 16, 0},
    {0xB1, (const uint8_t[]){0xC3, 0x0F, 0x18, 0x0B, 0x0F, 0x05, 0x09, 0x09, 0x08, 0x24, 0x06, 0x13, 0x13, 0x28, 0x2D, 0x15}, 16, 0},
    {0xFF, (const uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x11}, 5, 0},
    {0xB0, (const uint8_t[]){0x5D}, 1, 0},
    {0xB1, (const uint8_t[]){0x3F}, 1, 0},
    {0xB2, (const uint8_t[]){0x82}, 1, 0},
    {0xB3, (const uint8_t[]){0x80}, 1, 0},
    {0xB5, (const uint8_t[]){0x45}, 1, 0},
    {0xB7, (const uint8_t[]){0x85}, 1, 0},
    {0xB8, (const uint8_t[]){0x21}, 1, 0},
    {0xB9, (const uint8_t[]){0x10, 0x1F}, 2, 0},
    {0xBB, (const uint8_t[]){0x03}, 1, 0},
    {0xBC, (const uint8_t[]){0x3E}, 1, 0},
    {0xC1, (const uint8_t[]){0x78}, 1, 0},
    {0xC2, (const uint8_t[]){0x78}, 1, 0},
    {0xD0, (const uint8_t[]){0x88}, 1, 200},
    {0xE0, (const uint8_t[]){0x00, 0x00, 0x02}, 3, 0},
    {0xE1, (const uint8_t[]){0x04, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x20, 0x20}, 11, 0},
    {0xE2, (const uint8_t[]){0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 12, 0},
    {0xE3, (const uint8_t[]){0x00, 0x00, 0x33, 0x00}, 4, 0},
    {0xE4, (const uint8_t[]){0x22, 0x00}, 2, 0},
    {0xE5, (const uint8_t[]){0x04, 0x34, 0x9A, 0xA0, 0x06, 0x34, 0x9A, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 16, 0},
    {0xE6, (const uint8_t[]){0x00, 0x00, 0x33, 0x00}, 4, 0},
    {0xE7, (const uint8_t[]){0x22, 0x00}, 2, 0},
    {0xE8, (const uint8_t[]){0x05, 0x34, 0x9A, 0xA0, 0x07, 0x34, 0x9A, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 16, 0},
    {0xEB, (const uint8_t[]){0x02, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00}, 7, 0},
    {0xEC, (const uint8_t[]){0x00, 0x00}, 2, 0},
    {0xED, (const uint8_t[]){0xFA, 0x45, 0x0B, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xB0, 0x54, 0xAF}, 16, 0},
    {0xFF, (const uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x13}, 5, 0},
    {0xE8, (const uint8_t[]){0x00, 0x0E}, 2, 0},
    {0x11, NULL, 0, 120},
    {0xE8, (const uint8_t[]){0x00, 0x0C}, 2, 20},
    {0xE8, (const uint8_t[]){0x40, 0x00}, 2, 0},
    {0xFF, (const uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x00}, 5, 0},
    {0x29, NULL, 0, 20},
    {0x36, (const uint8_t[]){0x00}, 1, 0},
    {0x35, (const uint8_t[]){0x00}, 1, 0},
};


static esp_err_t send_commands(esp_lcd_panel_io_handle_t io, bool full)
{
    const main_lcd_debug_cmd_t *table = full ? s_st7701_command_video_init : s_st7701_command_pattern_init;
    size_t count = full ? sizeof(s_st7701_command_video_init)/sizeof(table[0]) : sizeof(s_st7701_command_pattern_init)/sizeof(table[0]);
    for(size_t i=0; i<count; ++i) {
        esp_err_t result = esp_lcd_panel_io_tx_param(io, table[i].cmd, table[i].data, table[i].data_len);
        if(result != ESP_OK) return result;
        if(table[i].delay_ms) vTaskDelay(pdMS_TO_TICKS(table[i].delay_ms));
    }
    return ESP_OK;
}
static esp_err_t create_raw(const bsp_display_config_t *config, bsp_display_diagnostic_mode_t mode, bsp_lcd_handles_t *handles)
{
    const float dpi_clock_freq_mhz = (config && config->dpi_clock_freq_mhz > 0.0f) ? config->dpi_clock_freq_mhz : 32.0f;
    const uint16_t lane_bit_rate_mbps = (config && config->lane_bit_rate_mbps) ? config->lane_bit_rate_mbps : BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS;
    const uint8_t lane_num = (config && config->lane_num) ? config->lane_num : BSP_LCD_MIPI_DSI_LANE_NUM;
    const uint16_t hsync_back_porch = (config && config->hsync_back_porch) ? config->hsync_back_porch : 60;
    const uint16_t hsync_pulse_width = (config && config->hsync_pulse_width) ? config->hsync_pulse_width : 12;
    const uint16_t hsync_front_porch = (config && config->hsync_front_porch) ? config->hsync_front_porch : 60;
    const uint16_t vsync_back_porch = (config && config->vsync_back_porch) ? config->vsync_back_porch : 30;
    const uint16_t vsync_pulse_width = (config && config->vsync_pulse_width) ? config->vsync_pulse_width : 4;
    const uint16_t vsync_front_porch = (config && config->vsync_front_porch) ? config->vsync_front_porch : 20;
    const lcd_color_rgb_pixel_format_t pixel_format = (config && config->pixel_format) ? config->pixel_format : LCD_COLOR_PIXEL_FORMAT_RGB565;
    const lcd_color_format_t in_color_format = (config && config->in_color_format) ? config->in_color_format : LCD_COLOR_FMT_RGB565;
    const lcd_color_format_t out_color_format = (config && config->out_color_format) ? config->out_color_format : LCD_COLOR_FMT_RGB565;
    const bool disable_lp = config ? config->disable_lp : false;
    const bool full_power_sequence = config ? config->use_full_power_sequence : false;


    ESP_RETURN_ON_ERROR(bsp_display_brightness_init(), "bsp_display", "brightness init failed");
    ESP_RETURN_ON_ERROR(bsp_display_backlight_on(), "bsp_display", "backlight on failed");
    ESP_RETURN_ON_ERROR(bsp_display_reset_gpio_set(true), "bsp_display", "reset high failed");
    vTaskDelay(pdMS_TO_TICKS(30));
    ESP_RETURN_ON_ERROR(bsp_display_reset_gpio_set(false), "bsp_display", "reset low failed");
    vTaskDelay(pdMS_TO_TICKS(30));
    ESP_RETURN_ON_ERROR(bsp_display_reset_gpio_set(true), "bsp_display", "reset high failed");
    vTaskDelay(pdMS_TO_TICKS(150));
    ESP_RETURN_ON_ERROR(bsp_display_port_power(), "bsp_display", "DSI PHY power failed");
    const esp_lcd_dsi_bus_config_t bus = {
        .bus_id = 0,
        .num_data_lanes = lane_num,
        /* Let ESP-IDF select the PLL reference for the P4 revision, as in normal display mode. */
        .phy_clk_src = 0,
        .lane_bit_rate_mbps = lane_bit_rate_mbps,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&bus, &handles->mipi_dsi_bus), "bsp_display", "DSI bus failed");
    bsp_diag_log("MAIN: command DSI bus ok");
    const esp_lcd_dbi_io_config_t dbi = {.virtual_channel=0, .lcd_cmd_bits=8, .lcd_param_bits=8};
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_dbi(handles->mipi_dsi_bus, &dbi, &handles->io), "bsp_display", "DBI IO failed");
    bsp_diag_log("MAIN: command DBI IO ok");
    ESP_RETURN_ON_ERROR(send_commands(handles->io, mode == BSP_DISPLAY_DIAGNOSTIC_RAW_DPI && full_power_sequence), "bsp_display", "panel commands failed");
    if(mode == BSP_DISPLAY_DIAGNOSTIC_SELF_TEST) {
        const uint8_t page_test[]={0x77,0x01,0x00,0x00,0x12};
        const uint8_t page_normal[]={0x77,0x01,0x00,0x00,0x00};
        const uint8_t d1=0x81, d2=0x08;
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(handles->io,0xFF,page_test,sizeof(page_test)), "bsp_display", "test page failed");
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(handles->io,0xD1,&d1,1), "bsp_display", "test D1 failed");
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(handles->io,0xD2,&d2,1), "bsp_display", "test D2 failed");
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(handles->io,0xFF,page_normal,sizeof(page_normal)), "bsp_display", "normal page failed");
    }
    if(mode != BSP_DISPLAY_DIAGNOSTIC_RAW_DPI) return ESP_OK;
    esp_lcd_dpi_panel_config_t dpi_config = {
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = dpi_clock_freq_mhz,
        .virtual_channel = 0,
        .pixel_format = pixel_format,
        .in_color_format = in_color_format,
        .out_color_format = out_color_format,
        .num_fbs = CONFIG_BSP_LCD_DPI_BUFFER_NUMS,
        .video_timing = {
            .h_size = BSP_LCD_H_RES,
            .v_size = BSP_LCD_V_RES,
            .hsync_back_porch = hsync_back_porch,
            .hsync_pulse_width = hsync_pulse_width,
            .hsync_front_porch = hsync_front_porch,
            .vsync_back_porch = vsync_back_porch,
            .vsync_pulse_width = vsync_pulse_width,
            .vsync_front_porch = vsync_front_porch,
        },
        .flags.use_dma2d = true,
        .flags.disable_lp = disable_lp,
    };


    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_dpi(handles->mipi_dsi_bus, &dpi_config, &handles->panel), "bsp_display", "DPI panel failed");
    return esp_lcd_panel_init(handles->panel);
}
esp_err_t bsp_display_new_diagnostic(const bsp_display_config_t *config,
    bsp_display_diagnostic_mode_t mode, bsp_lcd_handles_t *handles)
{
    if(!handles || (unsigned)mode > BSP_DISPLAY_DIAGNOSTIC_RAW_DPI)
        return ESP_ERR_INVALID_ARG;
    esp_err_t result = bsp_display_port_begin();
    if(result != ESP_OK) return result;
    bsp_lcd_handles_t work = {0};
    result = mode == BSP_DISPLAY_DIAGNOSTIC_VENDOR ? bsp_display_create_vendor(config, &work) : create_raw(config, mode, &work);
    result = bsp_display_port_finish(result, &work, true);
    if(result == ESP_OK) *handles = work;
    return result;
}
