#pragma once

#include "slashvibe_dashboard_lvgl.h"
#include "slashvibe_dashboard_lvgl_motion_catalog.h"

/* P4/Simulator shared bounded performance controller, driven by the renderer's unique UI tick.
 * Only scalars are cached. The caller's RenderState, task, or string pointers are not held. */
enum { SV_DASHBOARD_PAGE_MOTION_MAX_NODES = 48 };
typedef struct {
    bool enabled;
    bool initialized;
    bool suspended;
    bool force_settle;
    bool transition_active;
    bool selection_active;
    bool document_enabled;
    bool scroll_continuous;
    int32_t document_scroll_y;
    uint8_t requested_option_count;
    uint8_t requested_selection;
    uint8_t animated_nodes;
    bool detail;
    uint32_t started_ms;
    uint32_t duration_ms;
    int32_t from[10];
    int32_t value[10];
    int32_t scroll_target;
    int32_t presented_scroll_y;
    int32_t presented_thumb_y;
    int32_t presented_thumb_height;
    uint8_t selected_index;
    uint8_t option_count;
    sv_detail_waiting_option_layout_t waiting_options;
    uint32_t selection_started_ms;
    int32_t selection_from[SV_HOST_MAX_WAITING_ROWS];
    int32_t selection_value[SV_HOST_MAX_WAITING_ROWS];
    sv_dashboard_motion_track_t scroll;
} sv_dashboard_page_motion_t;

void sv_dashboard_page_motion_present(sv_dashboard_page_motion_t *motion,
                             sv_dashboard_lvgl_t *renderer,
                             const sv_dashboard_render_state_t *state,
                             uint32_t now_ms);
void sv_dashboard_page_motion_bounds(const sv_dashboard_lvgl_t *renderer,
                                     sv_detail_interaction_bounds_t *bounds);

void sv_dashboard_page_motion_stop(sv_dashboard_page_motion_t *motion,
                                   sv_dashboard_lvgl_t *renderer, uint32_t now_ms);
uint8_t sv_dashboard_page_motion_controllers(const sv_dashboard_page_motion_t *motion);
