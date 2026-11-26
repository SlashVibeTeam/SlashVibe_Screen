#include "slashvibe_draw_memory.h"

#include <stdint.h>

#include "esp_heap_caps.h"
#include "lvgl.h"
#include "src/draw/lv_draw_buf_private.h"

static void *font_buffer_malloc(size_t size, lv_color_format_t format)
{
    (void)format;
    if(size > SIZE_MAX - (LV_DRAW_BUF_ALIGN - 1U)) return NULL;
    size += LV_DRAW_BUF_ALIGN - 1U;
    if(size > 4096U) return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return heap_caps_malloc_prefer(size, 2,
                                  MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT,
                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void sv_draw_memory_init(void)
{
    lv_draw_buf_handlers_t *handlers = lv_draw_buf_get_font_handlers();
    handlers->buf_malloc_cb = font_buffer_malloc;
    handlers->buf_free_cb = heap_caps_free;
}
