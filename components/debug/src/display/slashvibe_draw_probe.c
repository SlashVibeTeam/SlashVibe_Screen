#include "slashvibe_perf_tools.h"
#include "esp_timer.h"
#include "lvgl_private.h"
#include "src/draw/sw/lv_draw_sw.h"
#include "src/draw/sw/blend/lv_draw_sw_blend.h"

#ifdef ESP_PLATFORM
#include "slashvibe_parallel_draw.h"
#define DRAW_SCOPE_BEGIN() sv_parallel_draw_begin()
#define DRAW_SCOPE_END() sv_parallel_draw_end()
#else
#define DRAW_SCOPE_BEGIN() ((void)0)
#define DRAW_SCOPE_END() ((void)0)
#endif

static _Thread_local bool s_text_active;
static _Thread_local sv_perf_text_probe_t s_text_probe;

#define SV_WRAP_DRAW_AREA(name, descriptor, kind) \
    void __real_lv_draw_sw_##name(lv_draw_task_t *task, descriptor *dsc, const lv_area_t *area); \
    void __wrap_lv_draw_sw_##name(lv_draw_task_t *task, descriptor *dsc, const lv_area_t *area) \
    { \
        DRAW_SCOPE_BEGIN(); \
        int64_t started = esp_timer_get_time(); \
        __real_lv_draw_sw_##name(task, dsc, area); \
        uint32_t elapsed = task->type == kind ? (uint32_t)(esp_timer_get_time() - started) : 0; \
        DRAW_SCOPE_END(); \
        if(task->type == kind) sv_perf_record_draw_duration(kind, elapsed); \
    }

#define SV_WRAP_DRAW(name, descriptor, kind) \
    void __real_lv_draw_sw_##name(lv_draw_task_t *task, descriptor *dsc); \
    void __wrap_lv_draw_sw_##name(lv_draw_task_t *task, descriptor *dsc) \
    { \
        DRAW_SCOPE_BEGIN(); \
        int64_t started = esp_timer_get_time(); \
        __real_lv_draw_sw_##name(task, dsc); \
        uint32_t elapsed = task->type == kind ? (uint32_t)(esp_timer_get_time() - started) : 0; \
        DRAW_SCOPE_END(); \
        if(task->type == kind) sv_perf_record_draw_duration(kind, elapsed); \
    }

SV_WRAP_DRAW_AREA(fill, lv_draw_fill_dsc_t, LV_DRAW_TASK_TYPE_FILL)
SV_WRAP_DRAW_AREA(border, const lv_draw_border_dsc_t, LV_DRAW_TASK_TYPE_BORDER)
SV_WRAP_DRAW_AREA(box_shadow, const lv_draw_box_shadow_dsc_t, LV_DRAW_TASK_TYPE_BOX_SHADOW)
SV_WRAP_DRAW_AREA(letter, const lv_draw_letter_dsc_t, LV_DRAW_TASK_TYPE_LETTER)
SV_WRAP_DRAW_AREA(layer, const lv_draw_image_dsc_t, LV_DRAW_TASK_TYPE_LAYER)
SV_WRAP_DRAW_AREA(arc, const lv_draw_arc_dsc_t, LV_DRAW_TASK_TYPE_ARC)
SV_WRAP_DRAW(line, const lv_draw_line_dsc_t, LV_DRAW_TASK_TYPE_LINE)
SV_WRAP_DRAW(triangle, const lv_draw_triangle_dsc_t, LV_DRAW_TASK_TYPE_TRIANGLE)
SV_WRAP_DRAW(mask_rect, const lv_draw_mask_rect_dsc_t, LV_DRAW_TASK_TYPE_MASK_RECTANGLE)

void __real_lv_draw_sw_label(lv_draw_task_t *task, const lv_draw_label_dsc_t *dsc, const lv_area_t *area);

void __wrap_lv_draw_sw_label(lv_draw_task_t *task, const lv_draw_label_dsc_t *dsc, const lv_area_t *area)
{
    if(task->type != LV_DRAW_TASK_TYPE_LABEL || s_text_active) {
        __real_lv_draw_sw_label(task, dsc, area);
        return;
    }
    s_text_probe = (sv_perf_text_probe_t){0};
    s_text_active = true;
    DRAW_SCOPE_BEGIN();
    int64_t started = esp_timer_get_time();
    __real_lv_draw_sw_label(task, dsc, area);
    uint32_t elapsed = (uint32_t)(esp_timer_get_time() - started);
    DRAW_SCOPE_END();
    s_text_active = false;
    sv_perf_record_draw_duration(LV_DRAW_TASK_TYPE_LABEL, elapsed);
    sv_perf_record_text_duration(&s_text_probe);
}

bool __real_lv_font_get_glyph_dsc(const lv_font_t *font, lv_font_glyph_dsc_t *dsc,
                                uint32_t letter, uint32_t next);

bool __wrap_lv_font_get_glyph_dsc(const lv_font_t *font, lv_font_glyph_dsc_t *dsc,
                                uint32_t letter, uint32_t next)
{
    if(!s_text_active) return __real_lv_font_get_glyph_dsc(font, dsc, letter, next);
    int64_t started = esp_timer_get_time();
    bool result = __real_lv_font_get_glyph_dsc(font, dsc, letter, next);
    s_text_probe.descriptor_us += (uint32_t)(esp_timer_get_time() - started);
    s_text_probe.descriptor_count++;
    return result;
}

const void *__real_lv_font_get_glyph_bitmap(lv_font_glyph_dsc_t *dsc, lv_draw_buf_t *buffer);

const void *__wrap_lv_font_get_glyph_bitmap(lv_font_glyph_dsc_t *dsc, lv_draw_buf_t *buffer)
{
    if(!s_text_active) return __real_lv_font_get_glyph_bitmap(dsc, buffer);
    int64_t started = esp_timer_get_time();
    const void *result = __real_lv_font_get_glyph_bitmap(dsc, buffer);
    uint32_t elapsed = (uint32_t)(esp_timer_get_time() - started);
    s_text_probe.bitmap_us += elapsed;
    s_text_probe.bitmap_count++;
    if(dsc != NULL && dsc->resolved_font != NULL) {
        const lv_font_t *font = dsc->resolved_font;
        unsigned index;
        for(index = 0; index < 8; index++) {
            sv_perf_bitmap_source_t *source = &s_text_probe.sources[index];
            if(source->font == NULL || source->font == font) {
                if(source->font == NULL) {
                    source->font = font;
                    source->format = UINT8_MAX;
                    if(font->get_glyph_bitmap == lv_font_get_bitmap_fmt_txt && font->dsc != NULL) {
                        const lv_font_fmt_txt_dsc_t *descriptor = font->dsc;
                        source->bpp = descriptor->bpp;
                        source->format = descriptor->bitmap_format;
                    }
                }
                source->total_us += elapsed;
                source->count++;
                if(elapsed >= source->max_us) {
                    source->max_us = elapsed;
                    source->glyph_width = dsc->box_w;
                    source->glyph_height = dsc->box_h;
                    source->buffer_address = buffer != NULL ? (uintptr_t)buffer->data : 0;
                    if(font->get_glyph_bitmap == lv_font_get_bitmap_fmt_txt && font->dsc != NULL) {
                        const lv_font_fmt_txt_dsc_t *descriptor = font->dsc;
                        if(descriptor->glyph_dsc != NULL && descriptor->glyph_bitmap != NULL) {
                            source->bitmap_address = (uintptr_t)(descriptor->glyph_bitmap +
                                descriptor->glyph_dsc[dsc->gid.index].bitmap_index);
                        }
                    }
                }
                break;
            }
        }
        if(index == 8) s_text_probe.source_overflow++;
    }
    return result;
}

void __real_lv_draw_sw_blend(lv_draw_task_t *task, const lv_draw_sw_blend_dsc_t *dsc);

void __wrap_lv_draw_sw_blend(lv_draw_task_t *task, const lv_draw_sw_blend_dsc_t *dsc)
{
    if(!s_text_active) {
        __real_lv_draw_sw_blend(task, dsc);
        return;
    }
    int64_t started = esp_timer_get_time();
    __real_lv_draw_sw_blend(task, dsc);
    s_text_probe.blend_us += (uint32_t)(esp_timer_get_time() - started);
    s_text_probe.blend_count++;
}

void __real_lv_draw_sw_image(lv_draw_task_t *task, const lv_draw_image_dsc_t *dsc, const lv_area_t *area);

void __wrap_lv_draw_sw_image(lv_draw_task_t *task, const lv_draw_image_dsc_t *dsc, const lv_area_t *area)
{
    int64_t started = esp_timer_get_time();
    DRAW_SCOPE_BEGIN();
    __real_lv_draw_sw_image(task, dsc, area);
    DRAW_SCOPE_END();
    if(task->type == LV_DRAW_TASK_TYPE_IMAGE) {
        uint32_t elapsed = (uint32_t)(esp_timer_get_time() - started);
        sv_perf_record_draw_duration(LV_DRAW_TASK_TYPE_IMAGE, elapsed);
        if(dsc != NULL) sv_perf_record_image_duration(dsc->src, elapsed);
    }
}

void __real_lv_draw_dispatch_wait_for_request(void);

void __wrap_lv_draw_dispatch_wait_for_request(void)
{
    int64_t started = esp_timer_get_time();
    __real_lv_draw_dispatch_wait_for_request();
    sv_perf_record_draw_duration(0, (uint32_t)(esp_timer_get_time() - started));
}
