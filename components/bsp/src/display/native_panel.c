#include "bsp/display_native.h"
#include "display_panel_profile.h"
#include "display_port.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "hal/mipi_dsi_hal.h"
#include "hal/mipi_dsi_host_ll.h"

#ifndef CONFIG_BSP_LCD_DPI_BUFFER_NUMS
#define CONFIG_BSP_LCD_DPI_BUFFER_NUMS 1
#endif
static const char *TAG = "bsp_panel";
static void (*s_diag_log)(const char *);
typedef struct { int bus_id; mipi_dsi_hal_context_t hal; void *pm_lock; } bsp_mipi_dsi_bus_private_t;
esp_err_t bsp_display_set_diag_callback(void (*callback)(const char *))
{
    if(callback == s_diag_log) return ESP_OK;
    if(!bsp_display_port_idle()) return ESP_ERR_INVALID_STATE;
    s_diag_log = callback;
    return ESP_OK;
}
void bsp_diag_log(const char *message) { if(s_diag_log != NULL) s_diag_log(message); }

static float bsp_display_cfg_float(float value, float default_value)
{
    return value > 0.0f ? value : default_value;
}

static uint16_t bsp_display_cfg_u16(uint16_t value, uint16_t default_value)
{
    return value ? value : default_value;
}

esp_err_t bsp_display_new(const bsp_display_config_t *config, esp_lcd_panel_handle_t *ret_panel, esp_lcd_panel_io_handle_t *ret_io)
{
    if (ret_panel == NULL || ret_io == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    bsp_lcd_handles_t handles = {0};
    esp_err_t ret = bsp_display_new_with_handles(config, &handles);

    if (ret == ESP_OK) {
        *ret_panel = handles.panel;
        *ret_io = handles.io;
    }

    return ret;
}

esp_err_t bsp_display_new_with_handles(const bsp_display_config_t *config, bsp_lcd_handles_t *ret_handles)
{
    if(!ret_handles) return ESP_ERR_INVALID_ARG;
    esp_err_t result = bsp_display_port_begin();
    if(result != ESP_OK) return result;
    bsp_lcd_handles_t work = {0};
    result = bsp_display_create_vendor(config, &work);
    result = bsp_display_port_finish(result, &work, false);
    if(result == ESP_OK) *ret_handles = work;
    return result;
}

esp_err_t bsp_display_create_vendor(const bsp_display_config_t *config, bsp_lcd_handles_t *ret_handles)
{
    esp_err_t ret = ESP_OK;
    esp_lcd_dsi_bus_handle_t mipi_dsi_bus = NULL;
    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_handle_t panel = NULL;
    const float dpi_clock_freq_mhz = config ? bsp_display_cfg_float(config->dpi_clock_freq_mhz, 32.0f) : 32.0f;
    const uint16_t lane_bit_rate_mbps = config ? bsp_display_cfg_u16(config->lane_bit_rate_mbps, BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS) : BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS;
    const uint8_t lane_num = (config && config->lane_num) ? config->lane_num : BSP_LCD_MIPI_DSI_LANE_NUM;
    const uint16_t hsync_back_porch = config ? bsp_display_cfg_u16(config->hsync_back_porch, 60) : 60;
    const uint16_t hsync_pulse_width = config ? bsp_display_cfg_u16(config->hsync_pulse_width, 12) : 12;
    const uint16_t hsync_front_porch = config ? bsp_display_cfg_u16(config->hsync_front_porch, 60) : 60;
    /* BOE HD397027C40 vendor timing: VBP/VSW/VFP = 30/4/20. */
    const uint16_t vsync_back_porch = config ? bsp_display_cfg_u16(config->vsync_back_porch, 30) : 30;
    const uint16_t vsync_pulse_width = config ? bsp_display_cfg_u16(config->vsync_pulse_width, 4) : 4;
    const uint16_t vsync_front_porch = config ? bsp_display_cfg_u16(config->vsync_front_porch, 20) : 20;
    const uint8_t bits_per_pixel = config ? (config->bits_per_pixel ? config->bits_per_pixel : 16) : 16;
    uint16_t init_cmds_size = 0;
    const st7701_lcd_init_cmd_t *init_cmds = bsp_display_panel_commands(config ? config->init_variant : 0, &init_cmds_size);
    const lcd_color_rgb_pixel_format_t pixel_format = config ? (config->pixel_format ? config->pixel_format : LCD_COLOR_PIXEL_FORMAT_RGB565) : LCD_COLOR_PIXEL_FORMAT_RGB565;
    const lcd_color_format_t in_color_format = config ? (config->in_color_format ? config->in_color_format : LCD_COLOR_FMT_RGB565) : LCD_COLOR_FMT_RGB565;
    const lcd_color_format_t out_color_format = config ? (config->out_color_format ? config->out_color_format : LCD_COLOR_FMT_RGB565) : LCD_COLOR_FMT_RGB565;
    const bool disable_lp = config ? config->disable_lp : false;
    const bool cmdtest_compatible_init = config && config->init_variant == 2;

    ESP_RETURN_ON_ERROR(bsp_display_brightness_init(), TAG, "Brightness init failed");
    bsp_diag_log("BSP: brightness init ok");
    ESP_RETURN_ON_ERROR(bsp_display_backlight_off(), TAG, "Brightness disable failed");
    bsp_diag_log("BSP: backlight off ok");
    ESP_RETURN_ON_ERROR(bsp_display_port_power(), TAG, "DSI PHY power failed");
    bsp_diag_log("BSP: DSI PHY power ok");

    /* create MIPI DSI bus first, it will initialize the DSI PHY as well */
    esp_lcd_dsi_bus_config_t bus_config = {
        .bus_id = 0,
        .num_data_lanes = lane_num,
        /* Let ESP-IDF select the PLL reference for the P4 revision. The old DEFAULT macro aborts on v3.x. */
        .phy_clk_src = 0,
        .lane_bit_rate_mbps = lane_bit_rate_mbps,
    };
    ESP_GOTO_ON_ERROR(esp_lcd_new_dsi_bus(&bus_config, &mipi_dsi_bus), err, TAG, "New DSI bus init failed");
    bsp_diag_log("BSP: DSI bus ok");

    ESP_LOGI(TAG, "Install MIPI DSI LCD control panel");
    // we use DBI interface to send LCD commands and parameters
    esp_lcd_dbi_io_config_t dbi_config = {
        .virtual_channel = 0,
        .lcd_cmd_bits = 8,   // according to the LCD ILI9881C spec
        .lcd_param_bits = 8, // according to the LCD ILI9881C spec
    };
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_io_dbi(mipi_dsi_bus, &dbi_config, &io), err, TAG, "New panel IO failed");
    bsp_diag_log("BSP: DBI panel IO ok");
    if(cmdtest_compatible_init) {
        bsp_mipi_dsi_bus_private_t *bus = (bsp_mipi_dsi_bus_private_t *)mipi_dsi_bus;
        mipi_dsi_host_ll_enable_cmd_ack(bus->hal.host, false);
        bsp_diag_log("BSP: DSI command ACK disabled");
    }

    ESP_LOGI(TAG, "Install ST7701 LCD panel");
    esp_lcd_dpi_panel_config_t dpi_config = {
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = dpi_clock_freq_mhz,
        .virtual_channel = 0,
        .pixel_format = pixel_format,
        .in_color_format = in_color_format,
        .out_color_format = out_color_format,
        .num_fbs = 1,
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
    dpi_config.num_fbs = config && config->frame_buffer_count ? config->frame_buffer_count : CONFIG_BSP_LCD_DPI_BUFFER_NUMS;

    st7701_vendor_config_t vendor_config = {
        .init_cmds = init_cmds,
        .init_cmds_size = init_cmds_size,
        .flags = {
            .use_mipi_interface = 1,
            .skip_mipi_sw_reset = cmdtest_compatible_init,
            .skip_mipi_auto_cmds = cmdtest_compatible_init,
        },
        .mipi_config = {
            .dsi_bus = mipi_dsi_bus,
            .dpi_config = &dpi_config,
        },
    };
    esp_lcd_panel_dev_config_t lcd_dev_config = {
        .bits_per_pixel = bits_per_pixel,
        .rgb_ele_order = BSP_LCD_COLOR_SPACE,
        .reset_gpio_num = BSP_LCD_RST,
        .vendor_config = &vendor_config,
    };
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_st7701(io, &lcd_dev_config, &panel), err, TAG, "Create ST7701 LCD panel failed");
    bsp_diag_log("BSP: ST7701 panel object ok");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_reset(panel), err, TAG, "LCD panel reset failed");
    bsp_diag_log("BSP: panel reset ok");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_init(panel), err, TAG, "LCD panel init failed");
    bsp_diag_log("BSP: panel init ok");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), err, TAG, "LCD panel display on failed");
    bsp_diag_log("BSP: panel display on ok");

    /* Return all handles */
    ret_handles->io = io;
    ret_handles->mipi_dsi_bus = mipi_dsi_bus;
    ret_handles->panel = panel;
    ret_handles->control = NULL;

    ESP_LOGI(TAG, "Display initialized");
    bsp_diag_log("BSP: display initialized");

    return ret;

err:
    *ret_handles = (bsp_lcd_handles_t){.panel = panel, .io = io, .mipi_dsi_bus = mipi_dsi_bus};
    return ret;
}

esp_lcd_panel_handle_t bsp_display_get_panel_handle(void) { return bsp_display_port_panel(); }
