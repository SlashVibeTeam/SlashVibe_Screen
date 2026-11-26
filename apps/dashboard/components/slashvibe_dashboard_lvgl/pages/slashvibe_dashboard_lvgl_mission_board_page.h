#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_dashboard_render_state.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"
#include "../widgets/slashvibe_dashboard_lvgl_effects.h"
#include "../widgets/slashvibe_dashboard_lvgl_provider_card.h"
#include "../widgets/slashvibe_dashboard_lvgl_task_row.h"

typedef struct {
    const lv_font_t *provider;
    const lv_font_t *provider_value;
    const lv_font_t *provider_badge;
    const lv_font_t *provider_metric;
    const lv_font_t *provider_support;
    const lv_font_t *token_value;
    const lv_font_t *token_value_medium;
    const lv_font_t *token_value_small;
    const lv_font_t *status;
    const lv_font_t *title;
    const lv_font_t *title_selected;
    const lv_font_t *empty;
    const lv_font_t *detail_body;
    const sv_dashboard_lvgl_status_breathing_profile_t *breathing;
    const sv_dashboard_lvgl_selection_glow_profile_t *selection_glow;
    bool reduced_motion;
    bool intro_enabled;
} sv_dashboard_lvgl_mission_board_page_config_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *header_scrim;
    lv_obj_t *header_content;
    lv_obj_t *bottom_scrim;
    lv_obj_t *viewport;
    lv_obj_t *track;
    lv_obj_t *empty_label;
    sv_dashboard_lvgl_provider_card_t provider_cards[2];
    sv_dashboard_lvgl_selection_glow_t selection_glow;
    sv_dashboard_lvgl_task_row_t rows[SLASHVIBE_APP_MAX_TASKS];
    sv_dashboard_lvgl_mission_board_page_config_t config;
    uint8_t focus_index;
    uint8_t selection_source_row;
    uint8_t selection_target_row;
    uint8_t window_start;
    uint8_t task_count;
    uint32_t scroll_intent_sequence;
    uint32_t last_focus_change_ms;
    uint64_t focus_task_id;
    uint64_t selection_source_task_id;
    uint64_t selection_target_task_id;
    sv_dashboard_motion_track_t scroll_motion;
    sv_dashboard_motion_track_t viewport_motion;
    sv_dashboard_motion_track_t focus_motion;
    sv_dashboard_motion_track_t focus_style_motion;
    sv_dashboard_motion_track_t selection_motion;
    sv_dashboard_motion_track_t selection_color_motion;
    sv_dashboard_motion_track_t token_transition_motion;
    uint16_t row_focus_mix_from[SLASHVIBE_APP_MAX_TASKS];
    uint16_t row_focus_mix_to[SLASHVIBE_APP_MAX_TASKS];
    uint16_t row_focus_mix[SLASHVIBE_APP_MAX_TASKS];
    uint32_t selection_color_from_rgb;
    uint32_t selection_color_to_rgb;
    uint32_t selection_color_rgb;
    int32_t selection_visual_y;
    int32_t selection_presented_x;
    int32_t selection_presented_y;
    int32_t selection_screen_anchor_y;
    int32_t viewport_presented_y;
    int32_t track_presented_y;
    lv_opa_t selection_visual_opa;
    uint32_t selection_visual_color_rgb;
    bool selection_visual_color_initialized;
    bool selection_presented_geometry_initialized;
    bool viewport_presented_y_initialized;
    bool track_presented_y_initialized;
    uint8_t periodic_controller_count;
    uint8_t logical_controller_count;
    uint8_t animated_node_count;
    uint16_t focus_progress_q16;
    uint16_t scroll_progress_q16;
    bool selection_transfer_active;
    bool selection_screen_anchor_active;
    bool token_expanded;
    bool token_transition_active;
    bool token_transition_target_expanded;
    bool numeric_feedback_enabled;
    uint64_t numeric_feedback_token_id;
    uint32_t numeric_feedback_generation;
    uint8_t numeric_feedback_value_role;
    uint32_t token_transition_generation;
    uint16_t token_transition_phase_q16;
    uint32_t intro_started_ms;
    int32_t intro_header_x;
    int32_t presented_list_translate_x;
    int32_t selected_row_bump_x;
    lv_opa_t intro_header_opa;
    lv_opa_t intro_selection_opa;
    lv_opa_t header_presentation_opa;
    lv_opa_t presented_list_opa;
    lv_opa_t presented_header_opa;
    lv_opa_t selection_base_opa;
    lv_opa_t selection_presentation_opa;
    uint8_t intro_visible_row_count;
    uint8_t intro_window_start;
    bool intro_row_animated[SLASHVIBE_APP_MAX_TASKS];
    bool intro_pending;
    bool intro_active;
    bool intro_completed;
    bool intro_selection_visible;
    bool selection_presentation_visible;
    bool list_presentation_initialized;
    bool header_presentation_initialized;
    char empty_text[64];
} sv_dashboard_lvgl_mission_board_page_t;

typedef struct {
    uint8_t focus_index;
    uint8_t window_start;
    uint8_t task_count;
    bool token_expanded;
    int32_t scroll_y;
    int32_t viewport_y;
    int32_t track_y;
    int32_t provider_width;
    int32_t provider_height;
    uint16_t focus_progress_q16;
    uint16_t scroll_progress_q16;
    uint8_t periodic_controller_count;
    uint8_t logical_controller_count;
    uint8_t animated_node_count;
    bool selection_transfer_active;
    bool token_transition_active;
    bool token_transition_target_expanded;
    uint32_t token_transition_generation;
    uint16_t token_transition_phase_q16;
    uint16_t numeric_roll_phase_q16;
    uint64_t numeric_roll_token_id;
    uint32_t numeric_roll_generation;
    uint8_t numeric_roll_value_role;
    uint8_t numeric_roll_changed_slot_count;
    uint8_t numeric_roll_glyph_node_count;
    bool numeric_roll_active;
    bool provider_health_color_active;
    uint64_t provider_health_color_token_id;
    uint32_t provider_health_color_generation;
    uint16_t provider_health_color_phase_q16;
    uint32_t provider_health_color_from_rgb;
    uint32_t provider_health_color_to_rgb;
    uint32_t provider_health_color_rgb;
    uint32_t selection_color_rgb;
    bool intro_active;
    bool intro_completed;
    bool selection_visible;
    uint8_t intro_visible_row_count;
    int32_t intro_header_x;
    int32_t list_translate_x;
    int32_t selected_row_bump_x;
    lv_opa_t header_content_opacity;
    lv_opa_t list_opacity;
    lv_opa_t selection_opacity;
    int32_t row_intro_y[SLASHVIBE_APP_MAX_TASKS];
    lv_opa_t row_intro_opa[SLASHVIBE_APP_MAX_TASKS];
    uint16_t row_intro_scale[SLASHVIBE_APP_MAX_TASKS];
    int32_t selection_x;
    int32_t selection_y;
    int32_t selection_width;
    int32_t selection_height;
    int32_t row_marker_x[SLASHVIBE_APP_MAX_TASKS];
    int32_t row_marker_y[SLASHVIBE_APP_MAX_TASKS];
    int32_t row_marker_width[SLASHVIBE_APP_MAX_TASKS];
    int32_t row_marker_height[SLASHVIBE_APP_MAX_TASKS];
    uint64_t row_task_id[SLASHVIBE_APP_MAX_TASKS];
    uint16_t row_focus_mix_q16[SLASHVIBE_APP_MAX_TASKS];
} sv_dashboard_lvgl_mission_board_inspection_t;

bool sv_dashboard_lvgl_mission_board_page_create(
    sv_dashboard_lvgl_mission_board_page_t *page,
    lv_obj_t *parent,
    const sv_dashboard_lvgl_mission_board_page_config_t *config);
void sv_dashboard_lvgl_mission_board_page_render(
    sv_dashboard_lvgl_mission_board_page_t *page,
    const sv_dashboard_render_state_t *state,
    uint32_t now_ms,
    bool motion_visible,
    uint8_t periodic_budget,
    uint8_t logical_budget,
    uint8_t animated_budget);
void sv_dashboard_lvgl_mission_board_page_tick_motion(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms,
    bool motion_visible,
    uint8_t periodic_budget,
    uint8_t logical_budget,
    uint8_t animated_budget);
void sv_dashboard_lvgl_mission_board_page_settle_motion(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms);
void sv_dashboard_lvgl_mission_board_page_set_visible(
    sv_dashboard_lvgl_mission_board_page_t *page,
    bool visible);
void sv_dashboard_lvgl_mission_board_page_reset(
    sv_dashboard_lvgl_mission_board_page_t *page);
void sv_dashboard_lvgl_mission_board_page_present_transition(
    sv_dashboard_lvgl_mission_board_page_t *page,
    int32_t selected_row_x,
    int32_t list_x,
    lv_opa_t list_opa,
    lv_opa_t header_opa,
    lv_opa_t selection_opa);
void sv_dashboard_lvgl_mission_board_page_settle_transition(
    sv_dashboard_lvgl_mission_board_page_t *page,
    bool list_visible);
int32_t sv_dashboard_lvgl_mission_board_page_scroll_y(
    const sv_dashboard_lvgl_mission_board_page_t *page);
lv_obj_t *sv_dashboard_lvgl_mission_board_page_root(
    sv_dashboard_lvgl_mission_board_page_t *page);
bool sv_dashboard_lvgl_mission_board_page_inspect(
    const sv_dashboard_lvgl_mission_board_page_t *page,
    sv_dashboard_lvgl_mission_board_inspection_t *out_inspection);
void sv_dashboard_lvgl_mission_board_page_stop_animations(
    sv_dashboard_lvgl_mission_board_page_t *page);
void sv_dashboard_lvgl_mission_board_page_deinit(
    sv_dashboard_lvgl_mission_board_page_t *page);
