#pragma once
#include "markdown.h"
#include "lvgl.h"
typedef struct sv_md_view sv_md_view_t;
typedef struct { const lv_font_t *body, *strong, *heading, *code;
    const lv_font_t *heading2, *heading3, *bullet;
    const lv_font_t *cjk_body, *cjk_strong, *cjk_heading, *cjk_heading2, *cjk_heading3, *cjk_code, *cjk_link;
    bool native_arrow, native_cjk_arrow, constrained_cjk; } sv_md_fonts_t;
#ifdef __cplusplus
extern "C" {
#endif

/* All view APIs must run on the LVGL/UI owner. Deleting parent frees the view.
 * The caller keeps supplied font objects alive for the view's lifetime. */
sv_md_view_t *sv_md_view_create(lv_obj_t *parent, sv_md_fonts_t fonts);
sv_md_result_t sv_md_view_set(sv_md_view_t *view,const char *text,size_t size);
lv_obj_t *sv_md_view_object(sv_md_view_t *view);
size_t sv_md_view_blocks(const sv_md_view_t *view);

void sv_md_view_set_accent(sv_md_view_t *view, lv_color_t accent);

/* Embedded content measurement; width/root geometry changes invalidate the cache.
 * Font pointers are fixed at view creation. Paint-only accent changes do not reflow. */
int32_t sv_md_view_measure_height(sv_md_view_t *view, int32_t width);
uint32_t sv_md_view_layout_passes(const sv_md_view_t *view);

void sv_md_view_set_compact(sv_md_view_t *view, bool compact);

#ifdef __cplusplus
}
#endif
