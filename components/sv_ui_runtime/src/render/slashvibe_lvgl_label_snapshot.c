#include "lvgl.h"

#include <stdint.h>

#if defined(ESP_PLATFORM) || defined(SLASHVIBE_LABEL_SNAPSHOT_ALLOC_TEST)
#include "esp_heap_caps.h"
#endif

#if defined(ESP_PLATFORM) && LV_USE_STDLIB_MALLOC != LV_STDLIB_CLIB
#error "Fast label snapshots require LVGL CLIB allocation for heap_caps/free compatibility"
#endif

void __real_lv_draw_label(lv_layer_t *layer,
                          const lv_draw_label_dsc_t *descriptor,
                          const lv_area_t *area);

static char *copy_snapshot_text(const char *source, size_t maximum_length)
{
    size_t length = lv_strnlen(source, maximum_length);
    if(length == SIZE_MAX) return NULL;
    size_t size = length + 1U;
#if defined(ESP_PLATFORM) || defined(SLASHVIBE_LABEL_SNAPSHOT_ALLOC_TEST)
    /* Same memory capability policy as glyph buffers. DMA excludes LP/RTC
     * RAM; it does not mean the text copy itself uses DMA. */
    char *copy = size > 4096U ?
        heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) :
        heap_caps_malloc_prefer(size, 2,
            MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    char *copy = lv_malloc(size);
#endif
    if(copy != NULL) {
        lv_memcpy(copy, source, length);
        copy[length] = '\0';
    }
    return copy;
}

/* DOTS labels temporarily restore/reapply their terminator during size
 * measurement. Snapshot before dispatch: the queued task owns the copy and
 * LVGL frees it through lv_free (CLIB free == heap_caps_free on ESP-IDF). */
void __wrap_lv_draw_label(lv_layer_t *layer,
                          const lv_draw_label_dsc_t *descriptor,
                          const lv_area_t *area)
{
    if(descriptor == NULL || descriptor->text_local ||
       descriptor->base.obj == NULL ||
       !lv_obj_check_type(descriptor->base.obj, &lv_label_class) ||
       lv_label_get_long_mode(descriptor->base.obj) != LV_LABEL_LONG_DOT ||
       descriptor->opa <= LV_OPA_MIN || descriptor->font == NULL ||
       descriptor->text == NULL || descriptor->text[0] == '\0') {
        __real_lv_draw_label(layer, descriptor, area);
        return;
    }

    char *text = copy_snapshot_text(descriptor->text, descriptor->text_length);
    LV_ASSERT_MALLOC(text);
    if(text == NULL) return;

    /* Set ownership before finalization can dispatch to a SW worker. Calling
     * the original with text_local=true would allocate/copy a second time. */
    lv_draw_task_t *task = lv_draw_add_task(layer, area, LV_DRAW_TASK_TYPE_LABEL);
    lv_draw_label_dsc_t *snapshot = lv_draw_task_get_label_dsc(task);
    *snapshot = *descriptor;
    snapshot->text = text;
    snapshot->text_local = true;
    snapshot->hint = NULL;
    lv_draw_finalize_task_creation(layer, task);
}
