#include "slashvibe_dashboard_lvgl.h"

#include "../internal/slashvibe_dashboard_lvgl_internal.h"

bool sv_dashboard_lvgl_detail_history_active_index(
    const sv_dashboard_lvgl_t *renderer,
    int8_t *out_active_index)
{
    if(renderer == NULL || !renderer->initialized ||
       out_active_index == NULL) {
        return false;
    }
    *out_active_index = renderer->detail.history_timeline.active_index;
    return true;
}
