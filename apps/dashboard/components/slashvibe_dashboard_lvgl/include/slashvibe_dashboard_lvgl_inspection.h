#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_dashboard_lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} sv_dashboard_lvgl_rect_t;

typedef enum {
    SV_DASHBOARD_LVGL_INSPECTION_DETAIL_MAIN = 0,
    SV_DASHBOARD_LVGL_INSPECTION_DETAIL_HISTORY,
    SV_DASHBOARD_LVGL_INSPECTION_DETAIL_CONTEXT,
    SV_DASHBOARD_LVGL_INSPECTION_DETAIL_VOICE,
} sv_dashboard_lvgl_inspection_detail_t;

typedef struct {
    sv_dashboard_core_page_t page;
    sv_dashboard_lvgl_inspection_detail_t detail_surface;
    uint32_t revision;
    uint8_t focus_index;
    uint8_t window_start;
    uint8_t task_count;
    bool token_expanded;
    bool selection_transfer_active;
    bool token_transition_active;
    bool token_transition_target_expanded;
    uint32_t token_transition_generation;
    uint16_t token_transition_phase_q16;
    bool numeric_roll_active;
    uint64_t numeric_roll_token_id;
    uint32_t numeric_roll_generation;
    uint16_t numeric_roll_phase_q16;
    uint8_t numeric_roll_value_role;
    uint8_t numeric_roll_changed_slot_count;
    uint8_t numeric_roll_glyph_node_count;
    bool provider_health_color_active;
    uint64_t provider_health_color_token_id;
    uint32_t provider_health_color_generation;
    uint16_t provider_health_color_phase_q16;
    uint32_t provider_health_color_from_rgb;
    uint32_t provider_health_color_to_rgb;
    uint32_t provider_health_color_rgb;
    uint32_t selection_color_rgb;
    bool detail_waiting_selection_active;
    bool detail_waiting_content_active;
    bool detail_content_transition_active;
    int32_t list_scroll_y;
    int32_t detail_track_y;
    int32_t detail_scrollbar_thumb_y;
    int32_t detail_scrollbar_thumb_height;
    int32_t detail_waiting_selection_y;
    int32_t detail_waiting_selection_target_y;
    int32_t detail_waiting_content_y;
    int8_t detail_waiting_content_direction;
    uint8_t detail_waiting_content_opa;
    int8_t detail_history_active_index;
    int32_t page_clip_x;
    int32_t page_child_x;
    int32_t page_selected_row_x;
    int32_t page_list_x;
    uint32_t page_choreography_elapsed_ms;
    uint16_t page_progress_q16;
    uint16_t page_choreography_progress_q16;
    uint8_t page_choreography;
    uint8_t page_list_opa;
    uint8_t page_list_header_opa;
    uint8_t page_detail_header_opa;
    uint32_t transition_generation;
    sv_dashboard_core_page_t transition_source_page;
    sv_dashboard_core_page_t transition_target_page;
    uint16_t focus_progress_q16;
    uint16_t scroll_progress_q16;
    uint16_t detail_scroll_progress_q16;
    uint16_t detail_waiting_selection_progress_q16;
    uint64_t detail_waiting_selected_option_id;
    uint64_t detail_waiting_content_bound_id;
    uint64_t detail_waiting_content_target_id;
    uint32_t detail_waiting_content_generation;
    uint8_t detail_waiting_content_phase;
    uint8_t detail_content_transition_phase;
    uint8_t detail_waiting_selected_option_index;
    uint8_t detail_activity_dot_count;
    uint8_t logical_controller_count;
    uint8_t periodic_controller_count;
    uint8_t animated_node_count;
    uint64_t motion_digest;
    sv_dashboard_lvgl_rect_t detail_header_title;
    sv_dashboard_lvgl_rect_t detail_status;
    sv_dashboard_lvgl_rect_t detail_scroll_section_header;
    sv_dashboard_lvgl_rect_t detail_scroll_section_meta;
    sv_dashboard_lvgl_rect_t detail_scrollbar;
    sv_dashboard_lvgl_rect_t detail_header_marker;
    sv_dashboard_lvgl_rect_t detail_viewport;
    sv_dashboard_lvgl_rect_t detail_history_timeline;
    sv_dashboard_lvgl_rect_t detail_history_marker;
    sv_dashboard_lvgl_rect_t detail_history_line;
    sv_dashboard_lvgl_rect_t detail_history_label;
    sv_dashboard_lvgl_rect_t row_marker[SLASHVIBE_APP_MAX_TASKS];
    sv_dashboard_lvgl_rect_t selection_frame;
    uint64_t row_task_id[SLASHVIBE_APP_MAX_TASKS];
    uint16_t row_focus_mix_q16[SLASHVIBE_APP_MAX_TASKS];
} sv_dashboard_lvgl_inspection_t;

bool sv_dashboard_lvgl_inspect(
    const sv_dashboard_lvgl_t *renderer,
    sv_dashboard_lvgl_inspection_t *out_inspection);
uint64_t sv_dashboard_lvgl_digest(const sv_dashboard_lvgl_t *renderer);

#ifdef __cplusplus
}
#endif
