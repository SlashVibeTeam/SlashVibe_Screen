#include "sv_debug_usb.h"
#include "main_lcd_debug.h"

#include <stdio.h>
#include <string.h>
#include "bsp/display.h"
#include "bsp/display_diagnostic.h"
#include <stdatomic.h>
#include "sv_sound_feedback.h"
#include "board_psram_diag.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "hal/mipi_dsi_brg_ll.h"
#include "hal/mipi_dsi_hal.h"
#include "hal/mipi_dsi_host_ll.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "usb_device_diag.h"

static const char *TAG = "main_lcd_debug";

#if CONFIG_SPIRAM
#define MAIN_LCD_DEBUG_SPIRAM_ENABLED 1
#else
#define MAIN_LCD_DEBUG_SPIRAM_ENABLED 0
#endif

typedef enum {
    MAIN_LCD_DEBUG_MODE_NONE = 0,
    MAIN_LCD_DEBUG_MODE_COMMAND_PATTERN,
    MAIN_LCD_DEBUG_MODE_DPI_PANEL,
} main_lcd_debug_mode_t;

static esp_lcd_panel_handle_t s_panel;
static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_dsi_bus_handle_t s_dsi_bus;
static bool s_started;
static bool s_starting;
static bool s_port_owned;
static esp_err_t s_last_start_ret = ESP_ERR_INVALID_STATE;
static esp_err_t s_last_pattern_ret = ESP_ERR_INVALID_STATE;
static esp_err_t s_last_dpi_pattern_ret = ESP_ERR_INVALID_STATE;
static main_lcd_debug_mode_t s_mode = MAIN_LCD_DEBUG_MODE_NONE;
static char s_pattern_name[16] = "none";
static char s_dpi_pattern_name[16] = "none";
static char s_start_profile[16] = "none";
static char s_video_mode_name[16] = "burst";
static SemaphoreHandle_t s_color_trans_done_sem;
static StaticSemaphore_t s_color_trans_done_storage;
static atomic_uint s_color_trans_done_count;
static atomic_uint s_refresh_done_count;
static volatile uint32_t s_color_trans_timeout_count;
static uint8_t *s_pending_pixels;
static StaticSemaphore_t s_operation_storage;
static SemaphoreHandle_t s_operation;
static portMUX_TYPE s_operation_init = portMUX_INITIALIZER_UNLOCKED;
static bool main_lcd_debug_lock(void)
{
    taskENTER_CRITICAL(&s_operation_init);
    if(!s_operation) s_operation = xSemaphoreCreateRecursiveMutexStatic(&s_operation_storage);
    SemaphoreHandle_t operation = s_operation;
    taskEXIT_CRITICAL(&s_operation_init);
    return operation && xSemaphoreTakeRecursive(operation, 0) == pdTRUE;
}
static bool main_lcd_debug_reap_pixels(void)
{
    if(!s_pending_pixels) return true;
    if(!s_color_trans_done_sem || xSemaphoreTake(s_color_trans_done_sem, 0) != pdTRUE) return false;
    heap_caps_free(s_pending_pixels);
    s_pending_pixels = NULL;
    return true;
}
static esp_err_t main_lcd_debug_abort_start(void)
{
    if(!s_port_owned) return ESP_OK;
    if(!main_lcd_debug_reap_pixels()) return ESP_ERR_NOT_FINISHED;
    esp_err_t result = bsp_display_release_diagnostic();
    /* The residual resources from the failure to recycle are still retained by the BSP; the upper layers no longer use the potentially deleted child handles. */
    s_panel = NULL; s_io = NULL; s_dsi_bus = NULL; s_port_owned = false;
    s_mode = MAIN_LCD_DEBUG_MODE_NONE;
    return result;
}
static uint8_t s_active_bits_per_pixel = 16;
static uint8_t s_active_lane_num = BSP_LCD_MIPI_DSI_LANE_NUM;
static esp_err_t s_last_video_mode_ret = ESP_ERR_INVALID_STATE;
static esp_err_t s_last_stream_ret = ESP_ERR_INVALID_STATE;
static bool s_video_stream_on;

typedef struct {
    int bus_id;
    mipi_dsi_hal_context_t hal;
    void *pm_lock;
} main_lcd_debug_dsi_bus_private_t;

static const bsp_display_config_t s_lcdtest_display_config = {
    .dpi_clock_freq_mhz = 30.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 44,
    .hsync_pulse_width = 2,
    .hsync_front_porch = 46,
    .vsync_back_porch = 16,
    .vsync_pulse_width = 5,
    .vsync_front_porch = 50,
    .disable_lp = false,
};

static const bsp_display_config_t s_lcdtest888_display_config = {
    .dpi_clock_freq_mhz = 30.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 44,
    .hsync_pulse_width = 2,
    .hsync_front_porch = 46,
    .vsync_back_porch = 16,
    .vsync_pulse_width = 5,
    .vsync_front_porch = 50,
    .bits_per_pixel = 24,
    .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB888,
    .in_color_format = LCD_COLOR_FMT_RGB888,
    .out_color_format = LCD_COLOR_FMT_RGB888,
    .disable_lp = false,
};

static const bsp_display_config_t s_lcdtest500_display_config = {
    .dpi_clock_freq_mhz = 30.0f,
    .lane_bit_rate_mbps = 500,
    .hsync_back_porch = 44,
    .hsync_pulse_width = 2,
    .hsync_front_porch = 46,
    .vsync_back_porch = 16,
    .vsync_pulse_width = 5,
    .vsync_front_porch = 50,
    .disable_lp = false,
};

static const bsp_display_config_t s_lcdtest888500_display_config = {
    .dpi_clock_freq_mhz = 30.0f,
    .lane_bit_rate_mbps = 500,
    .hsync_back_porch = 44,
    .hsync_pulse_width = 2,
    .hsync_front_porch = 46,
    .vsync_back_porch = 16,
    .vsync_pulse_width = 5,
    .vsync_front_porch = 50,
    .bits_per_pixel = 24,
    .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB888,
    .in_color_format = LCD_COLOR_FMT_RGB888,
    .out_color_format = LCD_COLOR_FMT_RGB888,
    .disable_lp = false,
};

static const bsp_display_config_t s_lcdtest_hs_display_config = {
    .dpi_clock_freq_mhz = 30.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 44,
    .hsync_pulse_width = 2,
    .hsync_front_porch = 46,
    .vsync_back_porch = 16,
    .vsync_pulse_width = 5,
    .vsync_front_porch = 50,
    .disable_lp = true,
};

static const bsp_display_config_t s_txt888_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .bits_per_pixel = 24,
    .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB888,
    .in_color_format = LCD_COLOR_FMT_RGB888,
    .out_color_format = LCD_COLOR_FMT_RGB888,
    .disable_lp = false,
};

static const bsp_display_config_t s_txt1000_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = 1000,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .disable_lp = false,
};

static const bsp_display_config_t s_txt8881000_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = 1000,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .bits_per_pixel = 24,
    .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB888,
    .in_color_format = LCD_COLOR_FMT_RGB888,
    .out_color_format = LCD_COLOR_FMT_RGB888,
    .disable_lp = false,
};

static const bsp_display_config_t s_txtlow_display_config = {
    .dpi_clock_freq_mhz = 15.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .disable_lp = false,
};

static const bsp_display_config_t s_txtlow1000_display_config = {
    .dpi_clock_freq_mhz = 15.0f,
    .lane_bit_rate_mbps = 1000,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .disable_lp = false,
};

static const bsp_display_config_t s_txt1lane_display_config = {
    .dpi_clock_freq_mhz = 15.0f,
    .lane_bit_rate_mbps = 500,
    .lane_num = 1,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .disable_lp = false,
};

static const bsp_display_config_t s_txtalt_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .init_variant = 1,
    .disable_lp = false,
};

static const bsp_display_config_t s_txtalt1000_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = 1000,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .init_variant = 1,
    .disable_lp = false,
};

static const bsp_display_config_t s_txtcmd_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .init_variant = 2,
    .disable_lp = false,
};

static const bsp_display_config_t s_txtcmd888_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .bits_per_pixel = 24,
    .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB888,
    .in_color_format = LCD_COLOR_FMT_RGB888,
    .out_color_format = LCD_COLOR_FMT_RGB888,
    .init_variant = 2,
    .disable_lp = false,
};

static const bsp_display_config_t s_cmdpi_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .disable_lp = false,
};

static const bsp_display_config_t s_cmdpi888_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .bits_per_pixel = 24,
    .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB888,
    .in_color_format = LCD_COLOR_FMT_RGB888,
    .out_color_format = LCD_COLOR_FMT_RGB888,
    .disable_lp = false,
};

static const bsp_display_config_t s_cmdpiseq_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .disable_lp = false,
    .use_full_power_sequence = true,
};

static const bsp_display_config_t s_cmdpiseq888_display_config = {
    .dpi_clock_freq_mhz = 32.0f,
    .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
    .hsync_back_porch = 60,
    .hsync_pulse_width = 12,
    .hsync_front_porch = 60,
    .vsync_back_porch = 30,
    .vsync_pulse_width = 4,
    .vsync_front_porch = 20,
    .bits_per_pixel = 24,
    .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB888,
    .in_color_format = LCD_COLOR_FMT_RGB888,
    .out_color_format = LCD_COLOR_FMT_RGB888,
    .disable_lp = false,
    .use_full_power_sequence = true,
};

IRAM_ATTR static bool main_lcd_debug_on_color_trans_done(esp_lcd_panel_handle_t panel,
                                                         esp_lcd_dpi_panel_event_data_t *edata,
                                                         void *user_ctx)
{
    (void)panel;
    (void)edata;
    (void)user_ctx;
    s_color_trans_done_count++;
    if (s_color_trans_done_sem) {
        BaseType_t task_woken = pdFALSE;
        xSemaphoreGiveFromISR(s_color_trans_done_sem, &task_woken);
        return task_woken == pdTRUE;
    }
    return false;
}

IRAM_ATTR static bool main_lcd_debug_on_refresh_done(esp_lcd_panel_handle_t panel,
                                                     esp_lcd_dpi_panel_event_data_t *edata,
                                                     void *user_ctx)
{
    (void)panel;
    (void)edata;
    (void)user_ctx;
    s_refresh_done_count++;
    return false;
}

static esp_err_t main_lcd_debug_backlight_set_impl(bool on)
{
    esp_err_t result = bsp_display_backlight_gpio_prepare(true);
    return result == ESP_OK ? bsp_display_backlight_gpio_write(on) : result;
}

static esp_err_t main_lcd_debug_reset_set_impl(bool high)
{
    return bsp_display_reset_gpio_set(high);
}

static esp_err_t main_lcd_debug_display_on_impl(bool on)
{
    if (s_panel) {
        return esp_lcd_panel_disp_on_off(s_panel, on);
    }
    if (s_io) {
        return esp_lcd_panel_io_tx_param(s_io, on ? 0x29 : 0x28, NULL, 0);
    }
    return ESP_ERR_INVALID_STATE;
}

static esp_err_t main_lcd_debug_prepare_callbacks(void)
{
    if(!s_color_trans_done_sem) s_color_trans_done_sem = xSemaphoreCreateBinaryStatic(&s_color_trans_done_storage);
    if(!s_color_trans_done_sem) return ESP_ERR_NO_MEM;
    const esp_lcd_dpi_panel_event_callbacks_t callbacks = {
        .on_color_trans_done = main_lcd_debug_on_color_trans_done,
        .on_refresh_done = main_lcd_debug_on_refresh_done,
    };
    return esp_lcd_dpi_panel_register_event_callbacks(s_panel, &callbacks, NULL);
}
static void main_lcd_debug_accept_handles(const bsp_lcd_handles_t *handles)
{
    s_panel = handles->panel; s_io = handles->io; s_dsi_bus = handles->mipi_dsi_bus;
    s_port_owned = true;
}
static esp_err_t main_lcd_debug_start_command_pattern(bool self_test)
{
    usb_device_diag_set_stage("MAIN: command pattern start");
    bsp_lcd_handles_t handles;
    esp_err_t result = bsp_display_new_diagnostic(NULL, self_test ? BSP_DISPLAY_DIAGNOSTIC_SELF_TEST : BSP_DISPLAY_DIAGNOSTIC_COMMAND, &handles);
    if(result != ESP_OK) return result;
    main_lcd_debug_accept_handles(&handles);
    s_mode = MAIN_LCD_DEBUG_MODE_COMMAND_PATTERN;
    snprintf(s_start_profile,sizeof(s_start_profile),"%s",self_test ? "cmdtest":"cmd");
    usb_device_diag_set_stage("MAIN: command pattern submitted");
    return ESP_OK;
}
#if CONFIG_SPIRAM
static esp_err_t main_lcd_debug_start_command_dpi_panel(const bsp_display_config_t *config, const char *profile)
{
    esp_err_t result = board_psram_diag_init();
    if(result != ESP_OK) return result;
    usb_device_diag_set_stage("MAIN: command-DPI start");
    bsp_lcd_handles_t handles;
    result = bsp_display_new_diagnostic(config, BSP_DISPLAY_DIAGNOSTIC_RAW_DPI, &handles);
    if(result != ESP_OK) return result;
    main_lcd_debug_accept_handles(&handles);
    s_active_bits_per_pixel = config && config->bits_per_pixel ? config->bits_per_pixel : 16;
    s_active_lane_num = config && config->lane_num ? config->lane_num : BSP_LCD_MIPI_DSI_LANE_NUM;
    s_video_stream_on = true; s_mode = MAIN_LCD_DEBUG_MODE_DPI_PANEL;
    snprintf(s_start_profile,sizeof(s_start_profile),"%s",profile ? profile:"cmdpi");
    result = main_lcd_debug_prepare_callbacks();
    if(result != ESP_OK) return result;
    return main_lcd_debug_draw_pattern("color");
}
#endif

static const char *main_lcd_debug_mode_name(void)
{
    switch (s_mode) {
    case MAIN_LCD_DEBUG_MODE_COMMAND_PATTERN:
        return "command-pattern";
    case MAIN_LCD_DEBUG_MODE_DPI_PANEL:
        return "dpi-panel";
    default:
        return "none";
    }
}

static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((uint16_t)(r & 0xF8) << 8) |
                      ((uint16_t)(g & 0xFC) << 3) |
                      ((uint16_t)b >> 3));
}

static void main_lcd_debug_pattern_rgb(const char *name, int x, int y, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (strcmp(name, "red") == 0) {
        *r = 255;
        *g = 0;
        *b = 0;
        return;
    }
    if (strcmp(name, "green") == 0) {
        *r = 0;
        *g = 255;
        *b = 0;
        return;
    }
    if (strcmp(name, "blue") == 0) {
        *r = 0;
        *g = 0;
        *b = 255;
        return;
    }
    if (strcmp(name, "white") == 0) {
        *r = 255;
        *g = 255;
        *b = 255;
        return;
    }
    if (strcmp(name, "black") == 0) {
        *r = 0;
        *g = 0;
        *b = 0;
        return;
    }
    if (strcmp(name, "checker") == 0) {
        uint8_t v = (((x / 40) + (y / 40)) & 1) ? 255 : 0;
        *r = v;
        *g = v;
        *b = v;
        return;
    }

    static const uint8_t bars[][3] = {
        {255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 0},
        {255, 0, 255}, {0, 255, 255}, {255, 255, 255}, {0, 0, 0},
    };
    int index = (x * (int)(sizeof(bars) / sizeof(bars[0]))) / BSP_LCD_H_RES;
    if (index < 0) {
        index = 0;
    }
    if (index >= (int)(sizeof(bars) / sizeof(bars[0]))) {
        index = (int)(sizeof(bars) / sizeof(bars[0])) - 1;
    }
    *r = bars[index][0];
    *g = bars[index][1];
    *b = bars[index][2];
}

static uint16_t main_lcd_debug_pattern_pixel(const char *name, int x, int y)
{
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    main_lcd_debug_pattern_rgb(name, x, y, &r, &g, &b);
    return rgb565(r, g, b);
}

static esp_err_t main_lcd_debug_draw_pattern_impl(const char *name)
{
    if(!main_lcd_debug_reap_pixels()) return ESP_ERR_NOT_FINISHED;
    if(!s_color_trans_done_sem) return ESP_ERR_INVALID_STATE;
    if (!s_panel || s_mode != MAIN_LCD_DEBUG_MODE_DPI_PANEL) {
        s_last_pattern_ret = ESP_ERR_INVALID_STATE;
        return s_last_pattern_ret;
    }
    if (!name || name[0] == '\0' || strcmp(name, "bars") == 0) {
        name = "color";
    }
    if (strcmp(name, "color") != 0 &&
        strcmp(name, "red") != 0 &&
        strcmp(name, "green") != 0 &&
        strcmp(name, "blue") != 0 &&
        strcmp(name, "white") != 0 &&
        strcmp(name, "black") != 0 &&
        strcmp(name, "checker") != 0) {
        s_last_pattern_ret = ESP_ERR_INVALID_ARG;
        return s_last_pattern_ret;
    }

    const int rows_per_chunk = 32;
    const size_t bytes_per_pixel = (s_active_bits_per_pixel == 24) ? 3 : 2;
    const size_t bytes = BSP_LCD_H_RES * rows_per_chunk * bytes_per_pixel;
    uint8_t *buf = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!buf) {
        buf = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!buf) {
        s_last_pattern_ret = ESP_ERR_NO_MEM;
        return s_last_pattern_ret;
    }

    for (int y = 0; y < BSP_LCD_V_RES; y += rows_per_chunk) {
        int rows = BSP_LCD_V_RES - y;
        if (rows > rows_per_chunk) {
            rows = rows_per_chunk;
        }
        for (int row = 0; row < rows; ++row) {
            for (int x = 0; x < BSP_LCD_H_RES; ++x) {
                if (s_active_bits_per_pixel == 24) {
                    uint8_t *pixel = &buf[(row * BSP_LCD_H_RES + x) * 3];
                    main_lcd_debug_pattern_rgb(name, x, y + row, &pixel[0], &pixel[1], &pixel[2]);
                } else {
                    ((uint16_t *)buf)[row * BSP_LCD_H_RES + x] =
                        main_lcd_debug_pattern_pixel(name, x, y + row);
                }
            }
        }
        (void)xSemaphoreTake(s_color_trans_done_sem, 0);
        s_last_pattern_ret = esp_lcd_panel_draw_bitmap(s_panel, 0, y, BSP_LCD_H_RES, y + rows, buf);
        if (s_last_pattern_ret != ESP_OK) {
            heap_caps_free(buf);
            return s_last_pattern_ret;
        }
        if (s_color_trans_done_sem &&
            xSemaphoreTake(s_color_trans_done_sem, pdMS_TO_TICKS(500)) != pdTRUE) {
            s_color_trans_timeout_count++;
            ESP_LOGW(TAG, "wait color transfer timeout at y=%d", y);
            s_pending_pixels = buf;
            s_last_pattern_ret = ESP_ERR_TIMEOUT;
            return s_last_pattern_ret;
        }
    }

    heap_caps_free(buf);
    snprintf(s_pattern_name, sizeof(s_pattern_name), "%s", name);
    usb_device_diag_local("MAIN pattern %s drawn", s_pattern_name);
    return ESP_OK;
}

#if CONFIG_SPIRAM
static esp_err_t main_lcd_debug_start_dpi_panel(const bsp_display_config_t *config, const char *profile)
{
    esp_err_t ret = board_psram_diag_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "PSRAM init before DPI failed: %s", esp_err_to_name(ret));
        return ret;
    }

    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < (BSP_LCD_H_RES * BSP_LCD_V_RES * 2)) {
        ESP_LOGW(TAG, "internal heap is smaller than one RGB565 frame buffer");
    }

    bsp_lcd_handles_t handles = {0};
    ret = bsp_display_new_diagnostic(config, BSP_DISPLAY_DIAGNOSTIC_VENDOR, &handles);
    s_last_start_ret = ret;
    if (ret != ESP_OK) {
        return ret;
    }

    main_lcd_debug_accept_handles(&handles);
    s_active_bits_per_pixel = (config && config->bits_per_pixel) ? config->bits_per_pixel : 16;
    s_active_lane_num = (config && config->lane_num) ? config->lane_num : BSP_LCD_MIPI_DSI_LANE_NUM;
    s_video_stream_on = true;
    s_mode = MAIN_LCD_DEBUG_MODE_DPI_PANEL;
    snprintf(s_start_profile, sizeof(s_start_profile), "%s", profile ? profile : "txt");

    (void)board_audio_diag_play_async(BOARD_AUDIO_DIAG_LCD_RETURNED);
    ret = esp_lcd_panel_disp_on_off(s_panel, true);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "panel display on failed: %s", esp_err_to_name(ret));
        usb_device_diag_set_stage("MAIN: display on failed");
        (void)board_audio_diag_play_async(BOARD_AUDIO_DIAG_ERROR);
        s_last_start_ret = ret;
        return ret;
    }

    ret = bsp_display_backlight_on();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "backlight on failed: %s", esp_err_to_name(ret));
        usb_device_diag_set_stage("MAIN: backlight on failed");
        (void)board_audio_diag_play_async(BOARD_AUDIO_DIAG_ERROR);
        s_last_start_ret = ret;
        return ret;
    }

    ret = main_lcd_debug_prepare_callbacks();
    if(ret != ESP_OK) return ret;

    ret = main_lcd_debug_kick();
    if (ret != ESP_OK) {
        return ret;
    }

    ret = main_lcd_debug_draw_pattern("color");
    s_last_start_ret = ret;
    return ret;
}
#endif

static esp_err_t main_lcd_debug_kick_impl(void)
{
    if (!s_io) {
        return ESP_ERR_INVALID_STATE;
    }

    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, 0x11, NULL, 0), TAG, "sleep out failed");
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, 0x29, NULL, 0), TAG, "display on command failed");
    if (s_panel) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(s_panel, true), TAG, "panel display on failed");
    }
    return bsp_display_backlight_on();
}

static esp_err_t main_lcd_debug_tx_cmd_impl(uint8_t cmd, const uint8_t *data, size_t data_len)
{
    if (!s_io) {
        return ESP_ERR_INVALID_STATE;
    }
    if (data_len > 0 && !data) {
        return ESP_ERR_INVALID_ARG;
    }
    if (data_len > 16) {
        return ESP_ERR_INVALID_SIZE;
    }

    return esp_lcd_panel_io_tx_param(s_io, cmd, data, data_len);
}

static esp_err_t main_lcd_debug_rx_cmd_impl(uint8_t cmd, uint8_t *data, size_t data_len)
{
    if (!s_io) {
        return ESP_ERR_INVALID_STATE;
    }
    if (data_len > 0 && !data) {
        return ESP_ERR_INVALID_ARG;
    }
    if (data_len > 16) {
        return ESP_ERR_INVALID_SIZE;
    }

    return esp_lcd_panel_io_rx_param(s_io, cmd, data, data_len);
}

static esp_err_t main_lcd_debug_self_test_impl(bool enable)
{
    if (!s_io) {
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t page_test[] = {0x77, 0x01, 0x00, 0x00, 0x12};
    const uint8_t page_normal[] = {0x77, 0x01, 0x00, 0x00, 0x00};
    const uint8_t d1_on[] = {0x81};
    const uint8_t d2_on[] = {0x08};
    const uint8_t off[] = {0x00};

    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, 0xFF, page_test, sizeof(page_test)),
                        TAG, "select test page failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, 0xD1, enable ? d1_on : off, 1),
                        TAG, "set test D1 failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, 0xD2, enable ? d2_on : off, 1),
                        TAG, "set test D2 failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, 0xFF, page_normal, sizeof(page_normal)),
                        TAG, "restore normal page failed");
    return ESP_OK;
}

static esp_err_t main_lcd_debug_dpi_pattern_impl(const char *name)
{
    if (!s_panel || s_mode != MAIN_LCD_DEBUG_MODE_DPI_PANEL) {
        s_last_dpi_pattern_ret = ESP_ERR_INVALID_STATE;
        return s_last_dpi_pattern_ret;
    }
    if (!name || name[0] == '\0') {
        name = "none";
    }

    mipi_dsi_pattern_type_t pattern = MIPI_DSI_PATTERN_NONE;
    if (strcmp(name, "none") == 0 || strcmp(name, "off") == 0) {
        pattern = MIPI_DSI_PATTERN_NONE;
        name = "none";
    } else if (strcmp(name, "vertical") == 0) {
        pattern = MIPI_DSI_PATTERN_BAR_VERTICAL;
    } else if (strcmp(name, "horizontal") == 0) {
        pattern = MIPI_DSI_PATTERN_BAR_HORIZONTAL;
    } else if (strcmp(name, "ber") == 0) {
        pattern = MIPI_DSI_PATTERN_BER_VERTICAL;
    } else {
        s_last_dpi_pattern_ret = ESP_ERR_INVALID_ARG;
        return s_last_dpi_pattern_ret;
    }

    s_last_dpi_pattern_ret = esp_lcd_dpi_panel_set_pattern(s_panel, pattern);
    if (s_last_dpi_pattern_ret == ESP_OK) {
        snprintf(s_dpi_pattern_name, sizeof(s_dpi_pattern_name), "%s", name);
        usb_device_diag_local("MAIN DPI pattern %s set", s_dpi_pattern_name);
    }
    return s_last_dpi_pattern_ret;
}

static esp_err_t main_lcd_debug_set_video_mode_impl(const char *name)
{
    if (!s_dsi_bus) {
        s_last_video_mode_ret = ESP_ERR_INVALID_STATE;
        return s_last_video_mode_ret;
    }
    if (!name || name[0] == '\0') {
        s_last_video_mode_ret = ESP_ERR_INVALID_ARG;
        return s_last_video_mode_ret;
    }

    mipi_dsi_ll_video_burst_type_t type = MIPI_DSI_LL_VIDEO_BURST_WITH_SYNC_PULSES;
    const char *stored_name = "burst";
    if (strcmp(name, "burst") == 0) {
        type = MIPI_DSI_LL_VIDEO_BURST_WITH_SYNC_PULSES;
        stored_name = "burst";
    } else if (strcmp(name, "pulse") == 0) {
        type = MIPI_DSI_LL_VIDEO_NON_BURST_WITH_SYNC_PULSES;
        stored_name = "pulse";
    } else if (strcmp(name, "event") == 0) {
        type = MIPI_DSI_LL_VIDEO_NON_BURST_WITH_SYNC_EVENTS;
        stored_name = "event";
    } else {
        s_last_video_mode_ret = ESP_ERR_INVALID_ARG;
        return s_last_video_mode_ret;
    }

    main_lcd_debug_dsi_bus_private_t *bus = (main_lcd_debug_dsi_bus_private_t *)s_dsi_bus;
    if (!bus->hal.host) {
        s_last_video_mode_ret = ESP_FAIL;
        return s_last_video_mode_ret;
    }
    mipi_dsi_host_ll_dpi_set_video_burst_type(bus->hal.host, type);
    snprintf(s_video_mode_name, sizeof(s_video_mode_name), "%s", stored_name);
    s_last_video_mode_ret = ESP_OK;
    usb_device_diag_local("MAIN video mode %s set", s_video_mode_name);
    return s_last_video_mode_ret;
}

static esp_err_t main_lcd_debug_stream_set_impl(bool on)
{
    if (!s_dsi_bus) {
        s_last_stream_ret = ESP_ERR_INVALID_STATE;
        return s_last_stream_ret;
    }

    main_lcd_debug_dsi_bus_private_t *bus = (main_lcd_debug_dsi_bus_private_t *)s_dsi_bus;
    if (!bus->hal.host || !bus->hal.bridge) {
        s_last_stream_ret = ESP_FAIL;
        return s_last_stream_ret;
    }

    mipi_dsi_brg_ll_enable_dpi_output(bus->hal.bridge, on);
    mipi_dsi_brg_ll_update_dpi_config(bus->hal.bridge);
    mipi_dsi_host_ll_enable_video_mode(bus->hal.host, on);
    mipi_dsi_host_ll_set_clock_lane_state(bus->hal.host,
                                          on ? MIPI_DSI_LL_CLOCK_LANE_STATE_AUTO :
                                               MIPI_DSI_LL_CLOCK_LANE_STATE_LP);
    s_video_stream_on = on;
    s_last_stream_ret = ESP_OK;
    usb_device_diag_local("MAIN stream %s", on ? "on" : "off");
    return s_last_stream_ret;
}

static esp_err_t main_lcd_debug_clock_lane_set_impl(const char *state)
{
    if (!s_dsi_bus) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!state || state[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }

    mipi_dsi_ll_clock_lane_state_t lane_state;
    if (strcmp(state, "auto") == 0) {
        lane_state = MIPI_DSI_LL_CLOCK_LANE_STATE_AUTO;
    } else if (strcmp(state, "hs") == 0) {
        lane_state = MIPI_DSI_LL_CLOCK_LANE_STATE_HS;
    } else if (strcmp(state, "lp") == 0) {
        lane_state = MIPI_DSI_LL_CLOCK_LANE_STATE_LP;
    } else {
        return ESP_ERR_INVALID_ARG;
    }

    main_lcd_debug_dsi_bus_private_t *bus = (main_lcd_debug_dsi_bus_private_t *)s_dsi_bus;
    if (!bus->hal.host) {
        return ESP_FAIL;
    }
    mipi_dsi_host_ll_set_clock_lane_state(bus->hal.host, lane_state);
    usb_device_diag_local("MAIN clock lane %s", state);
    return ESP_OK;
}

static esp_err_t main_lcd_debug_start_profile_impl(const char *profile)
{
    if (s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_starting) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t previous = main_lcd_debug_abort_start();
    if(previous != ESP_OK) return previous;
    if (!profile || profile[0] == '\0') {
        profile = "txt";
    }

    s_starting = true;
    usb_device_diag_set_stage("MAIN: start requested");
    (void)board_audio_diag_play_async(BOARD_AUDIO_DIAG_LCD_BEGIN);

    esp_err_t ret;
    if (strcmp(profile, "cmd") == 0 || strcmp(profile, "cmdtest") == 0) {
        ret = main_lcd_debug_start_command_pattern(strcmp(profile, "cmdtest") == 0);
    } else if (strcmp(profile, "cmdpi") == 0 || strcmp(profile, "cmdpi888") == 0 ||
               strcmp(profile, "cmdpiseq") == 0 || strcmp(profile, "cmdpiseq888") == 0) {
#if CONFIG_SPIRAM
        const bsp_display_config_t *config = &s_cmdpi_display_config;
        if (strcmp(profile, "cmdpi888") == 0) {
            config = &s_cmdpi888_display_config;
        } else if (strcmp(profile, "cmdpiseq") == 0) {
            config = &s_cmdpiseq_display_config;
        } else if (strcmp(profile, "cmdpiseq888") == 0) {
            config = &s_cmdpiseq888_display_config;
        }
        ret = main_lcd_debug_start_command_dpi_panel(config, profile);
#else
        sv_debug_usb_reply("SVDBG:MAIN CMDPI skipped because CONFIG_SPIRAM=0");
        ret = ESP_ERR_NOT_SUPPORTED;
#endif
    } else {
#if CONFIG_SPIRAM
        const bsp_display_config_t *config = NULL;
        if (strcmp(profile, "lcdtest") == 0) {
            config = &s_lcdtest_display_config;
        } else if (strcmp(profile, "lcdtest888") == 0) {
            config = &s_lcdtest888_display_config;
        } else if (strcmp(profile, "lcdtest500") == 0) {
            config = &s_lcdtest500_display_config;
        } else if (strcmp(profile, "lcdtest888500") == 0) {
            config = &s_lcdtest888500_display_config;
        } else if (strcmp(profile, "lcdtest-hs") == 0) {
            config = &s_lcdtest_hs_display_config;
        } else if (strcmp(profile, "txt888") == 0) {
            config = &s_txt888_display_config;
        } else if (strcmp(profile, "txt1000") == 0) {
            config = &s_txt1000_display_config;
        } else if (strcmp(profile, "txt8881000") == 0) {
            config = &s_txt8881000_display_config;
        } else if (strcmp(profile, "txtlow") == 0) {
            config = &s_txtlow_display_config;
        } else if (strcmp(profile, "txtlow1000") == 0) {
            config = &s_txtlow1000_display_config;
        } else if (strcmp(profile, "txt1lane") == 0) {
            config = &s_txt1lane_display_config;
        } else if (strcmp(profile, "txtalt") == 0) {
            config = &s_txtalt_display_config;
        } else if (strcmp(profile, "txtalt1000") == 0) {
            config = &s_txtalt1000_display_config;
        } else if (strcmp(profile, "txtcmd") == 0) {
            config = &s_txtcmd_display_config;
        } else if (strcmp(profile, "txtcmd888") == 0) {
            config = &s_txtcmd888_display_config;
        } else if (strcmp(profile, "txt") != 0) {
            ret = ESP_ERR_INVALID_ARG;
            goto done;
        }
        ret = main_lcd_debug_start_dpi_panel(config, profile);
#else
        sv_debug_usb_reply("SVDBG:MAIN DPI skipped because CONFIG_SPIRAM=0");
        ret = ESP_ERR_NOT_SUPPORTED;
#endif
    }

done:
    s_last_start_ret = ret;
    if (ret == ESP_OK) {
        s_started = true;
        (void)board_audio_diag_play_async(BOARD_AUDIO_DIAG_PATTERN_SUBMITTED);
    } else {
        esp_err_t released = main_lcd_debug_abort_start();
        if(released != ESP_OK) usb_device_diag_local("MAIN display cleanup pending %s", esp_err_to_name(released));
        usb_device_diag_set_stage("MAIN: start failed");
        (void)board_audio_diag_play_async(BOARD_AUDIO_DIAG_ERROR);
    }

    s_starting = false;
    return ret;
}

static esp_err_t main_lcd_debug_start_internal_pattern_impl(void)
{
    return main_lcd_debug_start_profile("txt");
}

static void main_lcd_debug_format_status_impl(char *buf, size_t buf_size)
{
    if (!buf || buf_size == 0) {
        return;
    }

    int bl_level = -1;
    int bl_en_level = -1;
    int rst_level = -1;
    if (BSP_LCD_BACKLIGHT != GPIO_NUM_NC) {
        gpio_input_enable(BSP_LCD_BACKLIGHT);
        bl_level = gpio_get_level(BSP_LCD_BACKLIGHT);
    }
    if (BSP_LCD_BACKLIGHT_ENABLE != GPIO_NUM_NC) {
        gpio_input_enable(BSP_LCD_BACKLIGHT_ENABLE);
        bl_en_level = gpio_get_level(BSP_LCD_BACKLIGHT_ENABLE);
    }
    if (BSP_LCD_RST != GPIO_NUM_NC) {
        gpio_input_enable(BSP_LCD_RST);
        rst_level = gpio_get_level(BSP_LCD_RST);
    }

    snprintf(buf, buf_size,
             "mode=%s profile=%s started=%d starting=%d panel=%p io=%p dsi=%p bl_gpio=%d bl=%d bl_en_gpio=%d bl_en=%d rst_gpio=%d rst=%d brightness=%d spi_ram=%d free_int=%lu lanes=%u bpp=%u stream=%d stream_last=%s vmode=%s vmode_last=%s pattern=%s pattern_last=%s dpi_pattern=%s dpi_last=%s color_done=%lu refresh_done=%lu color_timeout=%lu last=%s",
             main_lcd_debug_mode_name(),
             s_start_profile,
             s_started ? 1 : 0,
             s_starting ? 1 : 0,
             s_panel,
             s_io,
             s_dsi_bus,
             BSP_LCD_BACKLIGHT,
             bl_level,
             BSP_LCD_BACKLIGHT_ENABLE,
             bl_en_level,
             BSP_LCD_RST,
             rst_level,
             bsp_display_brightness_get(),
             MAIN_LCD_DEBUG_SPIRAM_ENABLED,
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             s_active_lane_num,
             s_active_bits_per_pixel,
             s_video_stream_on ? 1 : 0,
             esp_err_to_name(s_last_stream_ret),
             s_video_mode_name,
             esp_err_to_name(s_last_video_mode_ret),
             s_pattern_name,
             esp_err_to_name(s_last_pattern_ret),
             s_dpi_pattern_name,
             esp_err_to_name(s_last_dpi_pattern_ret),
             (unsigned long)s_color_trans_done_count,
             (unsigned long)s_refresh_done_count,
             (unsigned long)s_color_trans_timeout_count,
             esp_err_to_name(s_last_start_ret));
}

static void main_lcd_debug_format_dsi_status_impl(char *buf, size_t buf_size)
{
    if (!buf || buf_size == 0) {
        return;
    }
    if (!s_dsi_bus) {
        snprintf(buf, buf_size, "dsi=NULL last_stream=%s last_vmode=%s",
                 esp_err_to_name(s_last_stream_ret),
                 esp_err_to_name(s_last_video_mode_ret));
        return;
    }

    main_lcd_debug_dsi_bus_private_t *bus = (main_lcd_debug_dsi_bus_private_t *)s_dsi_bus;
    if (!bus->hal.host || !bus->hal.bridge) {
        snprintf(buf, buf_size, "host=%p bridge=%p last_stream=%s last_vmode=%s",
                 bus->hal.host,
                 bus->hal.bridge,
                 esp_err_to_name(s_last_stream_ret),
                 esp_err_to_name(s_last_video_mode_ret));
        return;
    }

    snprintf(buf, buf_size,
             "stream=%d host_cmd_mode=%u video_type=%u clk_auto=%u clk_hs_req=%u brg_dpi_en=%u brg_int=0x%08lx last_stream=%s vmode=%s last_vmode=%s",
             s_video_stream_on ? 1 : 0,
             (unsigned)bus->hal.host->mode_cfg.cmd_video_mode,
             (unsigned)bus->hal.host->vid_mode_cfg.vid_mode_type,
             (unsigned)bus->hal.host->lpclk_ctrl.auto_clklane_ctrl,
             (unsigned)bus->hal.host->lpclk_ctrl.phy_txrequestclkhs,
             (unsigned)bus->hal.bridge->dpi_misc_config.dpi_en,
             (unsigned long)mipi_dsi_brg_ll_get_interrupt_status(bus->hal.bridge),
             esp_err_to_name(s_last_stream_ret),
             s_video_mode_name,
             esp_err_to_name(s_last_video_mode_ret));
}

static bool main_lcd_debug_enter(bool starting)
{
    if(!main_lcd_debug_lock()) return false;
    if(!starting && s_port_owned && !s_started && !s_starting) {
        (void)xSemaphoreGiveRecursive(s_operation);
        return false;
    }
    return true;
}
static esp_err_t main_lcd_debug_leave(esp_err_t result)
{
    (void)xSemaphoreGiveRecursive(s_operation);
    return result;
}

esp_err_t main_lcd_debug_start_internal_pattern(void)
{
    if(!main_lcd_debug_enter(true)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_start_internal_pattern_impl());
}

esp_err_t main_lcd_debug_start_profile(const char *profile)
{
    if(!main_lcd_debug_enter(true)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_start_profile_impl(profile));
}

esp_err_t main_lcd_debug_backlight_set(bool on)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_backlight_set_impl(on));
}

esp_err_t main_lcd_debug_reset_set(bool high)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_reset_set_impl(high));
}

esp_err_t main_lcd_debug_display_on(bool on)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_display_on_impl(on));
}

esp_err_t main_lcd_debug_tx_cmd(uint8_t cmd, const uint8_t *data, size_t data_len)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_tx_cmd_impl(cmd, data, data_len));
}

esp_err_t main_lcd_debug_rx_cmd(uint8_t cmd, uint8_t *data, size_t data_len)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_rx_cmd_impl(cmd, data, data_len));
}

esp_err_t main_lcd_debug_kick(void)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_kick_impl());
}

esp_err_t main_lcd_debug_draw_pattern(const char *name)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_draw_pattern_impl(name));
}

esp_err_t main_lcd_debug_self_test(bool enable)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_self_test_impl(enable));
}

esp_err_t main_lcd_debug_dpi_pattern(const char *name)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_dpi_pattern_impl(name));
}

esp_err_t main_lcd_debug_set_video_mode(const char *name)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_set_video_mode_impl(name));
}

esp_err_t main_lcd_debug_stream_set(bool on)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_stream_set_impl(on));
}

esp_err_t main_lcd_debug_clock_lane_set(const char *state)
{
    if(!main_lcd_debug_enter(false)) return ESP_ERR_NOT_FINISHED;
    return main_lcd_debug_leave(main_lcd_debug_clock_lane_set_impl(state));
}

void main_lcd_debug_format_status(char *buf, size_t buf_size)
{
    if(!main_lcd_debug_lock()) {
        if(buf && buf_size) snprintf(buf, buf_size, "busy=1 last=ESP_ERR_NOT_FINISHED");
        return;
    }
    main_lcd_debug_format_status_impl(buf, buf_size);
    (void)xSemaphoreGiveRecursive(s_operation);
}

void main_lcd_debug_format_dsi_status(char *buf, size_t buf_size)
{
    if(!main_lcd_debug_lock()) {
        if(buf && buf_size) snprintf(buf, buf_size, "busy=1 last=ESP_ERR_NOT_FINISHED");
        return;
    }
    main_lcd_debug_format_dsi_status_impl(buf, buf_size);
    (void)xSemaphoreGiveRecursive(s_operation);
}
