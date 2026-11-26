#include "display_blend_accel.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "driver/ppa.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_memory_utils.h"
#include "esp_private/esp_cache_private.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"
#include "lvgl_private.h"
#include "src/draw/lv_draw.h"
#include "src/draw/sw/blend/lv_draw_sw_blend.h"
#include "src/draw/sw/blend/lv_draw_sw_blend_private.h"

static const char *TAG = "blend_accel";

#define DISPLAY_BLEND_ACCEL_MIN_PPA_PIXELS 4096U
#define DISPLAY_BLEND_ACCEL_ALPHA_PIXELS 40960U
#define DISPLAY_BLEND_ACCEL_FG_ALPHA 0xFFU
#define DISPLAY_BLEND_ACCEL_RGB565_BYTES 2U
#define DISPLAY_BLEND_ACCEL_FRAME_SLICE_ROWS 80U

static ppa_client_handle_t s_blend_handle;
static SemaphoreHandle_t s_ppa_lock;
static uint8_t *s_alpha_buf;
static size_t s_alpha_buf_size;
static size_t s_cache_align;
static bool s_ready;
static uint32_t s_disp_w;

static uint32_t s_candidate_calls;
static uint32_t s_ppa_hits;
static uint32_t s_cpu_passthrough;
static uint32_t s_ppa_failures;
static uint32_t s_lock_busy;
static esp_err_t s_last_ppa_ret = ESP_ERR_INVALID_STATE;
static uint32_t s_frame_ppa_calls;
static uint32_t s_frame_ppa_hits;
static uint32_t s_frame_ppa_failures;
static esp_err_t s_frame_ppa_last_ret = ESP_ERR_INVALID_STATE;

bool lv_draw_sw_rgb565_ppa_blend_enabled = false;

static size_t cache_align(void)
{
    if(s_cache_align == 0) {
        if(esp_cache_get_alignment(MALLOC_CAP_SPIRAM, &s_cache_align) != ESP_OK || s_cache_align == 0) {
            s_cache_align = 128;
        }
    }
    return s_cache_align;
}

static size_t align_up_size(size_t value, size_t align)
{
    return (value + align - 1U) & ~(align - 1U);
}

static bool can_try_ppa_fill(const lv_layer_t *layer,
                             const lv_draw_sw_blend_dsc_t *dsc,
                             const lv_area_t *block_area)
{
    if(!s_ready || !lv_draw_sw_rgb565_ppa_blend_enabled || !layer || !layer->draw_buf ||
            layer->color_format != LV_COLOR_FORMAT_RGB565) {
        return false;
    }

    if(dsc->src_buf != NULL) {
        return false;
    }

    if(dsc->blend_mode != LV_BLEND_MODE_NORMAL) {
        return false;
    }

    if(dsc->opa <= LV_OPA_MIN || dsc->opa >= LV_OPA_MAX) {
        return false;
    }

    if(dsc->mask_buf && dsc->mask_res != LV_DRAW_SW_MASK_RES_FULL_COVER) {
        return false;
    }

    uint32_t block_w = (uint32_t)lv_area_get_width(block_area);
    uint32_t bg_w = (uint32_t)lv_area_get_width(&layer->buf_area);
    if(s_disp_w != 0 && block_w < (s_disp_w / 2U)) {
        return false;
    }

    if(layer->draw_buf->header.stride != bg_w * DISPLAY_BLEND_ACCEL_RGB565_BYTES) {
        return false;
    }

    uint32_t pixels = (uint32_t)lv_area_get_size(block_area);
    if(pixels < DISPLAY_BLEND_ACCEL_MIN_PPA_PIXELS || pixels > s_alpha_buf_size) {
        return false;
    }

    void *bg_buf = layer->draw_buf->data;
    if(layer->draw_buf->data_size > s_alpha_buf_size * DISPLAY_BLEND_ACCEL_RGB565_BYTES) {
        return false;
    }
    if(!esp_ptr_dma_capable(bg_buf) && !esp_ptr_dma_ext_capable(bg_buf)) {
        return false;
    }

    size_t align = cache_align();
    if(!bg_buf || ((uintptr_t)bg_buf & (align - 1U)) != 0) {
        return false;
    }

    if(block_area->x1 < layer->buf_area.x1 || block_area->y1 < layer->buf_area.y1 ||
            block_area->x2 > layer->buf_area.x2 || block_area->y2 > layer->buf_area.y2) {
        return false;
    }

    return true;
}

static esp_err_t ppa_blend_solid_fill(lv_layer_t *layer,
                                      const lv_draw_sw_blend_dsc_t *dsc,
                                      const lv_area_t *block_area)
{
    void *bg_buf = layer->draw_buf->data;
    uint32_t bg_w = (uint32_t)lv_area_get_width(&layer->buf_area);
    uint32_t bg_h = (uint32_t)lv_area_get_height(&layer->buf_area);
    uint32_t block_w = (uint32_t)lv_area_get_width(block_area);
    uint32_t block_h = (uint32_t)lv_area_get_height(block_area);
    uint32_t bg_off_x = (uint32_t)(block_area->x1 - layer->buf_area.x1);
    uint32_t bg_off_y = (uint32_t)(block_area->y1 - layer->buf_area.y1);
    size_t align = cache_align();

    lv_color32_t c32 = lv_color_to_32(dsc->color, LV_OPA_COVER);
    ppa_blend_oper_config_t cfg = {
        .in_bg = {
            .buffer = bg_buf,
            .pic_w = bg_w,
            .pic_h = bg_h,
            .block_w = block_w,
            .block_h = block_h,
            .block_offset_x = bg_off_x,
            .block_offset_y = bg_off_y,
            .blend_cm = PPA_BLEND_COLOR_MODE_RGB565,
        },
        .in_fg = {
            .buffer = s_alpha_buf,
            .pic_w = block_w,
            .pic_h = block_h,
            .block_w = block_w,
            .block_h = block_h,
            .block_offset_x = 0,
            .block_offset_y = 0,
            .blend_cm = PPA_BLEND_COLOR_MODE_A8,
        },
        .out = {
            .buffer = bg_buf,
            .buffer_size = align_up_size(layer->draw_buf->data_size, align),
            .pic_w = bg_w,
            .pic_h = bg_h,
            .block_offset_x = bg_off_x,
            .block_offset_y = bg_off_y,
            .blend_cm = PPA_BLEND_COLOR_MODE_RGB565,
        },
        .bg_alpha_update_mode = PPA_ALPHA_FIX_VALUE,
        .bg_alpha_fix_val = LV_OPA_COVER,
        .fg_alpha_update_mode = PPA_ALPHA_FIX_VALUE,
        .fg_alpha_fix_val = dsc->opa,
        .fg_fix_rgb_val = {
            .b = c32.blue,
            .g = c32.green,
            .r = c32.red,
        },
        .bg_ck_en = false,
        .fg_ck_en = false,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };

    return ppa_do_blend(s_blend_handle, &cfg);
}

static bool ppa_buffer_ok(const void *buf, size_t size)
{
    if(!buf || size == 0) {
        return false;
    }

    if(!esp_ptr_dma_capable(buf) && !esp_ptr_dma_ext_capable(buf)) {
        return false;
    }

    size_t align = cache_align();
    return (((uintptr_t)buf & (align - 1U)) == 0) && ((size & (align - 1U)) == 0);
}

static esp_err_t ppa_blend_frame_slice(const uint16_t *src,
                                       uint16_t *dst,
                                       size_t frame_bytes,
                                       uint16_t width,
                                       uint16_t height,
                                       uint16_t y,
                                       uint16_t slice_h,
                                       uint8_t opa)
{
    if((size_t)width * (size_t)slice_h > s_alpha_buf_size) {
        return ESP_ERR_INVALID_SIZE;
    }

    ppa_blend_oper_config_t cfg = {
        .in_bg = {
            .buffer = (void *)src,
            .pic_w = width,
            .pic_h = height,
            .block_w = width,
            .block_h = slice_h,
            .block_offset_x = 0,
            .block_offset_y = y,
            .blend_cm = PPA_BLEND_COLOR_MODE_RGB565,
        },
        .in_fg = {
            .buffer = s_alpha_buf,
            .pic_w = width,
            .pic_h = slice_h,
            .block_w = width,
            .block_h = slice_h,
            .block_offset_x = 0,
            .block_offset_y = 0,
            .blend_cm = PPA_BLEND_COLOR_MODE_A8,
        },
        .out = {
            .buffer = dst,
            .buffer_size = align_up_size(frame_bytes, cache_align()),
            .pic_w = width,
            .pic_h = height,
            .block_offset_x = 0,
            .block_offset_y = y,
            .blend_cm = PPA_BLEND_COLOR_MODE_RGB565,
        },
        .bg_alpha_update_mode = PPA_ALPHA_FIX_VALUE,
        .bg_alpha_fix_val = LV_OPA_COVER,
        .fg_alpha_update_mode = PPA_ALPHA_FIX_VALUE,
        .fg_alpha_fix_val = opa,
        .fg_fix_rgb_val = {
            .b = 0xff,
            .g = 0xff,
            .r = 0xff,
        },
        .bg_ck_en = false,
        .fg_ck_en = false,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };

    return ppa_do_blend(s_blend_handle, &cfg);
}

bool lv_draw_sw_rgb565_ppa_blend_try(lv_draw_task_t *t,
                                     const lv_draw_sw_blend_dsc_t *dsc,
                                     const lv_area_t *block_area)
{
    if(!t || !dsc || !block_area) {
        return false;
    }

    lv_layer_t *layer = t->target_layer;
    if(can_try_ppa_fill(layer, dsc, block_area)) {
        s_candidate_calls++;
        if(xSemaphoreTake(s_ppa_lock, 0) == pdTRUE) {
            esp_err_t ret = ppa_blend_solid_fill(layer, dsc, block_area);
            s_last_ppa_ret = ret;
            xSemaphoreGive(s_ppa_lock);

            if(ret == ESP_OK) {
                s_ppa_hits++;
                return true;
            }

            s_ppa_failures++;
        } else {
            s_lock_busy++;
        }
        s_cpu_passthrough++;
    }

    return false;
}

esp_err_t display_blend_accel_init(lv_display_t *display)
{
    if(!display || lv_display_get_color_format(display) != LV_COLOR_FORMAT_RGB565) {
        return ESP_ERR_INVALID_ARG;
    }

    if(s_ready) {
        return ESP_OK;
    }

    uint32_t hor = (uint32_t)lv_display_get_horizontal_resolution(display);
    uint32_t ver = (uint32_t)lv_display_get_vertical_resolution(display);
    if(hor == 0 || ver == 0) {
        return ESP_ERR_INVALID_SIZE;
    }
    s_disp_w = hor;

    size_t align = cache_align();
    size_t alpha_pixels = (size_t)hor * ver;
    if(alpha_pixels > DISPLAY_BLEND_ACCEL_ALPHA_PIXELS) {
        alpha_pixels = DISPLAY_BLEND_ACCEL_ALPHA_PIXELS;
    }
    size_t alpha_size = align_up_size(alpha_pixels, align);
    s_alpha_buf = heap_caps_aligned_alloc(align, alpha_size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if(!s_alpha_buf) {
        s_alpha_buf = heap_caps_aligned_alloc(align, alpha_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if(!s_alpha_buf) {
        ESP_LOGW(TAG, "alpha buffer alloc failed (%u x %u)", (unsigned)hor, (unsigned)ver);
        return ESP_ERR_NO_MEM;
    }
    memset(s_alpha_buf, DISPLAY_BLEND_ACCEL_FG_ALPHA, alpha_size);
    s_alpha_buf_size = alpha_size;

    ppa_client_config_t blend_cfg = {
        .oper_type = PPA_OPERATION_BLEND,
        .max_pending_trans_num = 1,
    };
    esp_err_t ret = ppa_register_client(&blend_cfg, &s_blend_handle);
    if(ret != ESP_OK) {
        heap_caps_free(s_alpha_buf);
        s_alpha_buf = NULL;
        s_alpha_buf_size = 0;
        ESP_LOGW(TAG, "PPA blend client unavailable: %s", esp_err_to_name(ret));
        return ret;
    }

    s_ppa_lock = xSemaphoreCreateMutex();
    if(!s_ppa_lock) {
        ppa_unregister_client(s_blend_handle);
        heap_caps_free(s_alpha_buf);
        s_alpha_buf = NULL;
        s_alpha_buf_size = 0;
        s_blend_handle = NULL;
        return ESP_ERR_NO_MEM;
    }

    s_ready = true;
    ESP_LOGI(TAG, "RGB565 semi-transparent fill PPA hook ready, alpha_buf=%u align=%u min_pixels=%u",
             (unsigned)s_alpha_buf_size,
             (unsigned)align,
             (unsigned)DISPLAY_BLEND_ACCEL_MIN_PPA_PIXELS);
    return ESP_OK;
}

bool display_blend_accel_ready(void)
{
    return s_ready;
}

bool display_blend_accel_enabled(void)
{
    return lv_draw_sw_rgb565_ppa_blend_enabled;
}

void display_blend_accel_set_enabled(bool enabled)
{
    lv_draw_sw_rgb565_ppa_blend_enabled = enabled;
}

esp_err_t display_blend_accel_blend_rgb565_to_white(const uint16_t *src,
                                                    uint16_t *dst,
                                                    size_t frame_bytes,
                                                    uint16_t width,
                                                    uint16_t height,
                                                    uint8_t opa)
{
    s_frame_ppa_calls++;

    if(!s_ready || !s_blend_handle || !s_ppa_lock) {
        s_frame_ppa_failures++;
        s_frame_ppa_last_ret = ESP_ERR_INVALID_STATE;
        return s_frame_ppa_last_ret;
    }

    if(!src || !dst || width == 0 || height == 0 || frame_bytes == 0) {
        s_frame_ppa_failures++;
        s_frame_ppa_last_ret = ESP_ERR_INVALID_ARG;
        return s_frame_ppa_last_ret;
    }

    size_t pixels = (size_t)width * (size_t)height;
    size_t needed_bytes = pixels * DISPLAY_BLEND_ACCEL_RGB565_BYTES;
    if(frame_bytes < needed_bytes || !ppa_buffer_ok(src, frame_bytes) || !ppa_buffer_ok(dst, frame_bytes)) {
        s_frame_ppa_failures++;
        s_frame_ppa_last_ret = ESP_ERR_INVALID_ARG;
        return s_frame_ppa_last_ret;
    }

    if(xSemaphoreTake(s_ppa_lock, 0) != pdTRUE) {
        s_frame_ppa_failures++;
        s_frame_ppa_last_ret = ESP_ERR_TIMEOUT;
        return s_frame_ppa_last_ret;
    }

    esp_err_t ret = ESP_OK;
    uint16_t y = 0;
    while(y < height) {
        uint16_t slice_h = (uint16_t)(height - y);
        if(slice_h > DISPLAY_BLEND_ACCEL_FRAME_SLICE_ROWS) {
            slice_h = DISPLAY_BLEND_ACCEL_FRAME_SLICE_ROWS;
        }

        ret = ppa_blend_frame_slice(src, dst, frame_bytes, width, height, y, slice_h, opa);
        if(ret != ESP_OK) {
            break;
        }
        y = (uint16_t)(y + slice_h);
    }

    xSemaphoreGive(s_ppa_lock);
    s_frame_ppa_last_ret = ret;
    if(ret == ESP_OK) {
        s_frame_ppa_hits++;
    } else {
        s_frame_ppa_failures++;
    }

    return ret;
}

void display_blend_accel_format_status(char *buf, size_t buf_size)
{
    if(!buf || buf_size == 0) {
        return;
    }

    snprintf(buf,
             buf_size,
             "mode=sw%d+ppa_hook ready=%d en=%d alpha=%u min_px=%u min_w=%u cand=%lu ppa=%lu sw=%lu fail=%lu busy=%lu last=%s frame=%lu/%lu/%lu/%s",
             CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT,
             s_ready ? 1 : 0,
             lv_draw_sw_rgb565_ppa_blend_enabled ? 1 : 0,
             (unsigned)s_alpha_buf_size,
             (unsigned)DISPLAY_BLEND_ACCEL_MIN_PPA_PIXELS,
             (unsigned)(s_disp_w / 2U),
             (unsigned long)s_candidate_calls,
             (unsigned long)s_ppa_hits,
             (unsigned long)s_cpu_passthrough,
             (unsigned long)s_ppa_failures,
             (unsigned long)s_lock_busy,
             esp_err_to_name(s_last_ppa_ret),
             (unsigned long)s_frame_ppa_calls,
             (unsigned long)s_frame_ppa_hits,
             (unsigned long)s_frame_ppa_failures,
             esp_err_to_name(s_frame_ppa_last_ret));
}
