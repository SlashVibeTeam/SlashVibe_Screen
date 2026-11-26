#include "bsp/display_native.h"
#include "recovery_display.h"

#include <stdio.h>
#include <string.h>

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#define PHYSICAL_WIDTH BSP_LCD_H_RES
#define PHYSICAL_HEIGHT BSP_LCD_V_RES
#define LOGICAL_WIDTH 800
#define LOGICAL_HEIGHT 480
#define FRAME_BYTES (PHYSICAL_WIDTH * PHYSICAL_HEIGHT * sizeof(uint16_t))



typedef enum {
    RECOVERY_DISPLAY_STARTING = 0,
    RECOVERY_DISPLAY_READY,
    RECOVERY_DISPLAY_RECEIVING,
    RECOVERY_DISPLAY_VERIFYING,
    RECOVERY_DISPLAY_COMPLETE,
    RECOVERY_DISPLAY_ABORTED,
    RECOVERY_DISPLAY_TEST,
} recovery_display_state_t;

static const char *TAG = "recovery_display";
static esp_lcd_panel_handle_t s_panel;
static uint16_t *s_frame;
static recovery_display_state_t s_state = RECOVERY_DISPLAY_STARTING;
static size_t s_expected_size;
static size_t s_written;
static uint32_t s_revision = 1U;
static uint32_t s_drawn_revision;
static TickType_t s_last_draw;
static esp_err_t s_init_result = ESP_ERR_INVALID_STATE;



static const uint8_t s_font_5x7[59][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},
    {0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},
    {0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},
    {0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},
    {0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},
    {0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},
    {0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},
    {0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},
    {0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},
    {0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},
    {0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},
    {0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},
    {0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},
    {0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},
    {0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},
    {0x61,0x51,0x49,0x45,0x43},
};

static uint16_t rgb565(uint8_t red, uint8_t green, uint8_t blue)
{
    return (uint16_t)(((uint16_t)(red & 0xF8U) << 8U) |
                      ((uint16_t)(green & 0xFCU) << 3U) |
                      ((uint16_t)blue >> 3U));
}

static void set_pixel(int x, int y, uint16_t color)
{
    if(s_frame == NULL || x < 0 || x >= LOGICAL_WIDTH ||
       y < 0 || y >= LOGICAL_HEIGHT) return;
    /* Maintain consistency with the 270° display rotation of the main application. */
    const int physical_x = y;
    const int physical_y = LOGICAL_WIDTH - 1 - x;
    s_frame[physical_y * PHYSICAL_WIDTH + physical_x] = color;
}

static void fill_rect(int x, int y, int width, int height, uint16_t color)
{
    for(int row = 0; row < height; ++row) {
        for(int column = 0; column < width; ++column) {
            set_pixel(x + column, y + row, color);
        }
    }
}

static void draw_text(const char *text, int x, int y, int scale, uint16_t color)
{
    for(size_t index = 0; text[index] != '\0'; ++index) {
        unsigned char character = (unsigned char)text[index];
        if(character >= 'a' && character <= 'z') character -= 'a' - 'A';
        if(character < 0x20U || character > 0x5AU) character = '?';
        const uint8_t *glyph = s_font_5x7[character - 0x20U];
        for(int column = 0; column < 5; ++column) {
            for(int row = 0; row < 7; ++row) {
                if((glyph[column] & (1U << row)) == 0U) continue;
                fill_rect(x + (int)index * 6 * scale + column * scale,
                          y + row * scale, scale, scale, color);
            }
        }
    }
}

static const char *state_name(recovery_display_state_t state)
{
    switch(state) {
    case RECOVERY_DISPLAY_READY: return "USB READY";
    case RECOVERY_DISPLAY_RECEIVING: return "RECEIVING UPDATE";
    case RECOVERY_DISPLAY_VERIFYING: return "VERIFYING IMAGE";
    case RECOVERY_DISPLAY_COMPLETE: return "UPDATE COMPLETE";
    case RECOVERY_DISPLAY_ABORTED: return "TRANSFER ABORTED";
    case RECOVERY_DISPLAY_TEST: return "DISPLAY TEST";
    default: return "STARTING";
    }
}

static void draw_screen(void)
{
    const uint16_t background = rgb565(7, 12, 14);
    const uint16_t foreground = rgb565(235, 242, 242);
    const uint16_t accent = s_state == RECOVERY_DISPLAY_ABORTED ?
        rgb565(255, 82, 82) : rgb565(52, 211, 153);
    const uint16_t muted = rgb565(116, 139, 145);
    for(size_t index = 0; index < FRAME_BYTES / sizeof(uint16_t); ++index) {
        s_frame[index] = background;
    }

    fill_rect(0, 0, 12, LOGICAL_HEIGHT, accent);
    draw_text("SLASHVIBE", 60, 54, 5, foreground);
    draw_text("RECOVERY", 60, 108, 5, accent);
    draw_text(state_name(s_state), 60, 205, 4, foreground);

    fill_rect(60, 286, 680, 24, rgb565(25, 40, 44));
    unsigned percent = s_expected_size > 0U ?
        (unsigned)((s_written * 100U) / s_expected_size) : 0U;
    if(percent > 100U) percent = 100U;
    if(s_state == RECOVERY_DISPLAY_COMPLETE || s_state == RECOVERY_DISPLAY_TEST) {
        percent = 100U;
    }
    fill_rect(60, 286, (int)(680U * percent / 100U), 24, accent);

    char progress[32];
    snprintf(progress, sizeof(progress), "%u%%", percent);
    draw_text(progress, 60, 338, 4, foreground);
    draw_text("CONNECT USB TO UPDATE", 60, 410, 3, muted);

    if(s_state == RECOVERY_DISPLAY_TEST) {
        static const uint16_t bars[] = {0xF800, 0x07E0, 0x001F, 0xFFE0};
        for(size_t index = 0; index < sizeof(bars) / sizeof(bars[0]); ++index) {
            fill_rect(610 + (int)index * 32, 54, 24, 96, bars[index]);
        }
    }
    esp_err_t result = esp_lcd_panel_draw_bitmap(
        s_panel, 0, 0, PHYSICAL_WIDTH, PHYSICAL_HEIGHT, s_frame);
    if(result != ESP_OK) {
        ESP_LOGE(TAG, "Recovery frame draw failed: %s", esp_err_to_name(result));
    }
}

static esp_err_t initialize_panel(void)
{
    bsp_display_config_t config = *bsp_display_v6_profile();
    config.frame_buffer_count = 1;
    config.skip_backlight_init = true;
    bsp_lcd_handles_t handles;
    esp_err_t result = bsp_display_new_with_handles(&config, &handles);
    if(result == ESP_OK) s_panel = handles.panel;
    return result;
}

esp_err_t slashvibe_recovery_display_init(void)
{
#if !CONFIG_SLASHVIBE_RECOVERY_DISPLAY_ENABLE
    s_init_result = ESP_ERR_NOT_SUPPORTED;
    return s_init_result;
#else
    ESP_RETURN_ON_ERROR(bsp_display_backlight_gpio_prepare(false), TAG, "backlight GPIO failed");
    ESP_RETURN_ON_ERROR(bsp_display_backlight_gpio_write(false), TAG, "backlight blank failed");

    s_frame = heap_caps_aligned_alloc(64, FRAME_BYTES,
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(s_frame == NULL) {
        s_init_result = ESP_ERR_NO_MEM;
        return s_init_result;
    }
    s_init_result = initialize_panel();
    if(s_init_result != ESP_OK) return s_init_result;
    draw_screen();
    ESP_RETURN_ON_ERROR(bsp_display_backlight_gpio_write(true),
                        TAG, "backlight enable failed");
    s_drawn_revision = s_revision;
    ESP_LOGI(TAG, "Raw Recovery display ready");
    return ESP_OK;
#endif
}

void slashvibe_recovery_display_set_usb_ready(void)
{
    s_state = RECOVERY_DISPLAY_READY;
    ++s_revision;
}

bool slashvibe_recovery_display_ota_event(const usb_ota_event_t *event, void *user)
{
    (void)user;
    if(event == NULL) return false;
    s_expected_size = event->expected_size;
    s_written = event->written;
    switch(event->type) {
    case USB_OTA_EVENT_BEGIN:
    case USB_OTA_EVENT_FLASH_BEGIN:
    case USB_OTA_EVENT_PROGRESS:
        s_state = RECOVERY_DISPLAY_RECEIVING;
        break;
    case USB_OTA_EVENT_VERIFYING:
        s_state = RECOVERY_DISPLAY_VERIFYING;
        break;
    case USB_OTA_EVENT_DONE:
        s_state = RECOVERY_DISPLAY_COMPLETE;
        break;
    case USB_OTA_EVENT_ABORT:
        s_state = RECOVERY_DISPLAY_ABORTED;
        break;
    }
    ++s_revision;
    return true;
}

void slashvibe_recovery_display_poll(void)
{
    if(s_init_result != ESP_OK || s_drawn_revision == s_revision) return;
    TickType_t now = xTaskGetTickCount();
    if(now - s_last_draw < pdMS_TO_TICKS(100)) return;
    s_last_draw = now;
    draw_screen();
    s_drawn_revision = s_revision;
}

void slashvibe_recovery_display_show_test(void)
{
    s_state = RECOVERY_DISPLAY_TEST;
    s_expected_size = 100U;
    s_written = 100U;
    ++s_revision;
}

void slashvibe_recovery_display_format_status(char *buffer, size_t size)
{
    if(buffer == NULL || size == 0U) return;
    snprintf(buffer, size,
             "SVDBG:DISPLAY raw=1 ready=%d state=%s written=%u expected=%u error=%s",
             s_init_result == ESP_OK ? 1 : 0,
             state_name(s_state),
             (unsigned)s_written,
             (unsigned)s_expected_size,
             esp_err_to_name(s_init_result));
}
