#include "slashvibe_dashboard_lvgl_detail_surfaces.h"

#include "slashvibe_dashboard_lvgl_detail_surface_internal.h"

void sv_dashboard_lvgl_detail_history_update_reading_marker(
    sv_dashboard_lvgl_detail_page_t *page,
    int32_t history_scroll_y)
{
    if(page == NULL) return;
    (void)history_scroll_y;
    int8_t active_index = page->surface ==
                                  SV_DASHBOARD_LVGL_DETAIL_SURFACE_HISTORY &&
                              page->history_timeline.count > 0U ?
        (int8_t)(page->history_timeline.count - 1U) : -1;
    sv_dashboard_lvgl_timeline_set_active(
        &page->history_timeline,
        active_index,
        sv_detail_surface_status_color(page->state),
        !page->config.reduced_motion);
}
