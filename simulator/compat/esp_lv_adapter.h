#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "lvgl.h"

static inline esp_err_t esp_lv_adapter_set_dummy_draw(lv_display_t *display,
                                                       bool enabled)
{
    (void)display;
    (void)enabled;
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t esp_lv_adapter_get_dummy_draw_frame_buffers(
    lv_display_t *display,
    void **front,
    void **back,
    void **spare,
    size_t *size,
    uint16_t *width,
    uint16_t *height,
    uint8_t *color_bytes)
{
    (void)display;
    (void)front;
    (void)back;
    (void)spare;
    (void)size;
    (void)width;
    (void)height;
    (void)color_bytes;
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t esp_lv_adapter_dummy_draw_blit(
    lv_display_t *display,
    int32_t x1,
    int32_t y1,
    int32_t x2,
    int32_t y2,
    const void *pixels,
    bool wait)
{
    (void)display;
    (void)x1;
    (void)y1;
    (void)x2;
    (void)y2;
    (void)pixels;
    (void)wait;
    return ESP_ERR_NOT_SUPPORTED;
}
