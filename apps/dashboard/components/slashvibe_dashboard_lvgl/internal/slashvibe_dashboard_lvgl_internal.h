#pragma once

/*
 * Private retained renderer state.  The public facade deliberately exposes
 * only an opaque handle; page and widget modules include this header when
 * they need to coordinate their own LVGL object tree.
 */

#include "slashvibe_dashboard_lvgl.h"
#include "../widgets/slashvibe_dashboard_lvgl_task_row.h"
#include "../widgets/slashvibe_dashboard_lvgl_provider_card.h"
#include "../pages/slashvibe_dashboard_lvgl_mission_board_page.h"
#include "../pages/slashvibe_dashboard_lvgl_diagnostics_page.h"
#include "../pages/slashvibe_dashboard_lvgl_detail_page.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"
#include "../motion/slashvibe_dashboard_lvgl_page_motion.h"

typedef enum {
    SV_DASHBOARD_PAGE_CHOREOGRAPHY_NONE = 0,
    SV_DASHBOARD_PAGE_CHOREOGRAPHY_ENTER_DETAIL,
    SV_DASHBOARD_PAGE_CHOREOGRAPHY_EXIT_DETAIL,
} sv_dashboard_page_choreography_t;

struct sv_dashboard_lvgl {
    lv_obj_t *root;
    sv_dashboard_lvgl_mission_board_page_t mission_board;
    sv_dashboard_lvgl_diagnostics_page_t diagnostics;
    sv_dashboard_lvgl_detail_page_t detail;
    lv_obj_t *detail_cover;
    lv_obj_t *diagnostics_cover;
    sv_dashboard_lvgl_config_t config;
    sv_dashboard_page_motion_t staggered_motion;
    sv_dashboard_core_page_t page;
    sv_dashboard_core_page_t transition_page;
    lv_obj_t *transition_root;
    lv_obj_t *transition_content;
    sv_dashboard_motion_track_t page_clip_motion;
    sv_dashboard_motion_track_t page_motion;
    sv_dashboard_motion_track_t page_choreography_motion;
    int32_t page_clip_x;
    int32_t page_child_x;
    int32_t page_selected_row_x;
    int32_t page_list_x;
    uint32_t page_choreography_elapsed_ms;
    uint16_t page_progress_q16;
    uint16_t page_choreography_progress_q16;
    uint32_t transition_generation;
    sv_dashboard_core_page_t transition_source_page;
    sv_dashboard_core_page_t transition_target_page;
    uint32_t now_ms;
    uint8_t logical_controller_count;
    uint8_t periodic_controller_count;
    uint8_t animated_node_count;
    uint32_t revision;
    char empty_text[64];
    sv_dashboard_page_choreography_t page_choreography;
    lv_opa_t page_list_opa;
    lv_opa_t page_list_header_opa;
    lv_opa_t page_detail_header_opa;
    bool page_bump_enabled;
    bool transition_exiting;
    bool initialized;
};

bool sv_dashboard_lvgl_internal_is_initialized(
    const sv_dashboard_lvgl_t *renderer);
sv_dashboard_core_page_t sv_dashboard_lvgl_internal_page(
    const sv_dashboard_lvgl_t *renderer);
void sv_dashboard_lvgl_internal_emit_input(
    sv_dashboard_lvgl_t *renderer,
    sv_dashboard_local_input_t input);
