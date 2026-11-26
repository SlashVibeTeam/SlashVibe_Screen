#include "slashvibe_dashboard_lvgl_detail_document.h"

#include <stddef.h>
#include <string.h>

enum {
    DETAIL_DOCUMENT_SECTION_GAP = 24,
};

/* Presentation order is intentionally centralized. It is not business state:
 * presence and content still come from the immutable RenderState. */
static const sv_dashboard_lvgl_detail_document_section_t s_section_order[] = {
    SV_DASHBOARD_DETAIL_DOCUMENT_HISTORY,
    SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY,
    SV_DASHBOARD_DETAIL_DOCUMENT_VOICE,
};

void sv_dashboard_lvgl_detail_document_layout(
    const sv_dashboard_lvgl_detail_document_input_t *input,
    sv_dashboard_lvgl_detail_document_layout_t *layout)
{
    if(layout == NULL) return;
    memset(layout, 0, sizeof(*layout));
    if(input == NULL) return;

    int32_t cursor = 0;
    bool has_visible_section = false;
    for(size_t index = 0U;
        index < sizeof(s_section_order) / sizeof(s_section_order[0]);
        ++index) {
        sv_dashboard_lvgl_detail_document_section_t section =
            s_section_order[index];
        if(!input->visible[section]) continue;
        int32_t height = input->height[section] > 0 ?
            input->height[section] : 1;
        if(has_visible_section) cursor += DETAIL_DOCUMENT_SECTION_GAP;
        layout->visible[section] = true;
        layout->y[section] = cursor;
        layout->height[section] = height;
        cursor += height;
        has_visible_section = true;
    }
    layout->content_height = cursor;
    if(layout->content_height < input->viewport_height) {
        layout->content_height = input->viewport_height;
    }
}
