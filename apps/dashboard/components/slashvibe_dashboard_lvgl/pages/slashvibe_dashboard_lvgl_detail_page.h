#pragma once
#include "markdown_view.h"

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_dashboard_lvgl.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"
#include "../widgets/slashvibe_dashboard_lvgl_detail_components.h"
#include "../widgets/slashvibe_dashboard_lvgl_detail_section_header.h"
#include "../widgets/slashvibe_dashboard_lvgl_effects.h"
#include "../widgets/slashvibe_dashboard_lvgl_host_focus.h"
#include "../widgets/slashvibe_dashboard_lvgl_text_roll.h"
#include "detail/slashvibe_dashboard_lvgl_detail_document.h"

enum {
    SV_DASHBOARD_LVGL_DETAIL_TRANSITION_TRANSLATE_PX = 28,
};

typedef enum {
    SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_PRIMARY = 0,
    SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_HISTORY,
    SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_VOICE,
    SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_COUNT =
        SV_DASHBOARD_MOTION_PAGE_DETAIL_BODY_GROUPS,
} sv_dashboard_lvgl_detail_transition_body_t;

enum {
    SV_DASHBOARD_LVGL_DETAIL_TRANSITION_TOTAL_MS =
        SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS -
            SV_DASHBOARD_MOTION_PAGE_LEAD_MS,
    SV_DASHBOARD_LVGL_DETAIL_TRANSITION_ANIMATED_NODE_COUNT =
        1 + SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_COUNT,
};

typedef enum {
    SV_DASHBOARD_LVGL_DETAIL_SURFACE_MAIN = 0,
    SV_DASHBOARD_LVGL_DETAIL_SURFACE_HISTORY,
    SV_DASHBOARD_LVGL_DETAIL_SURFACE_CONTEXT,
    SV_DASHBOARD_LVGL_DETAIL_SURFACE_VOICE,
} sv_dashboard_lvgl_detail_surface_t;

typedef enum {
    SV_DASHBOARD_HISTORY_UNAVAILABLE = 0,
    SV_DASHBOARD_HISTORY_EMPTY,
    SV_DASHBOARD_HISTORY_AVAILABLE,
} sv_dashboard_history_state_t;

typedef enum {
    SV_DASHBOARD_DETAIL_CONTENT_STABLE = 0,
    SV_DASHBOARD_DETAIL_CONTENT_LEAD,
    SV_DASHBOARD_DETAIL_CONTENT_FADE_OUT,
    SV_DASHBOARD_DETAIL_CONTENT_FADE_IN,
} sv_dashboard_detail_content_phase_t;

typedef enum {
    SV_DASHBOARD_WAITING_CONTENT_STABLE = 0,
    SV_DASHBOARD_WAITING_CONTENT_HOLD,
    SV_DASHBOARD_WAITING_CONTENT_EXIT,
    SV_DASHBOARD_WAITING_CONTENT_ENTER,
} sv_dashboard_waiting_content_phase_t;

typedef struct {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} sv_dashboard_lvgl_detail_rect_t;

typedef struct {
    const lv_font_t *title;
    const lv_font_t *header;
    const lv_font_t *status;
    const lv_font_t *meta;
    const lv_font_t *body;
    const lv_font_t *step;
    const lv_font_t *current_step;
    const lv_font_t *output;
    const lv_font_t *history_meta;
    const lv_font_t *history_body;
    const sv_dashboard_lvgl_status_breathing_profile_t *breathing;
    const sv_dashboard_lvgl_selection_glow_profile_t *selection_glow;
    bool reduced_motion;
    bool staggered_page_motion;
    sv_md_fonts_t markdown_fonts;
} sv_dashboard_lvgl_detail_page_config_t;

typedef struct {
    sv_dashboard_lvgl_detail_surface_t surface;
    bool host_focus_active;
    bool host_focus_animating;
    bool waiting_content_active;
    bool content_transition_active;
    bool presentation_active;
    bool presentation_entering;
    int32_t root_x;
    int32_t track_y;
    int32_t scrollbar_thumb_y;
    int32_t scrollbar_thumb_height;
    int32_t waiting_selection_y;
    int32_t waiting_selection_target_y;
    int32_t waiting_content_y;
    int8_t waiting_content_direction;
    uint8_t waiting_content_opa;
    int8_t history_active_index;
    uint16_t scroll_progress_q16;
    uint16_t presentation_progress_q16;
    int32_t title_root_translate_x;
    lv_opa_t title_root_opa;
    int32_t body_root_translate_x[
        SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_COUNT];
    lv_opa_t body_root_opa[
        SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_COUNT];
    uint64_t waiting_selected_option_id;
    uint64_t waiting_content_bound_id;
    uint64_t waiting_content_target_id;
    uint32_t waiting_content_generation;
    sv_dashboard_waiting_content_phase_t waiting_content_phase;
    sv_dashboard_detail_content_phase_t content_transition_phase;
    uint8_t waiting_selected_option_index;
    uint8_t activity_dot_count;
    uint8_t logical_controller_count;
    uint8_t periodic_controller_count;
    uint8_t animated_node_count;
    sv_dashboard_lvgl_detail_rect_t header_title;
    sv_dashboard_lvgl_detail_rect_t status;
    sv_dashboard_lvgl_detail_rect_t scroll_section_header;
    sv_dashboard_lvgl_detail_rect_t scroll_section_meta;
    sv_dashboard_lvgl_detail_rect_t scrollbar;
    sv_dashboard_lvgl_detail_rect_t header_marker;
    sv_dashboard_lvgl_detail_rect_t viewport;
    sv_dashboard_lvgl_detail_rect_t history_timeline;
    sv_dashboard_lvgl_detail_rect_t history_marker;
    sv_dashboard_lvgl_detail_rect_t history_line;
    sv_dashboard_lvgl_detail_rect_t history_label;
} sv_dashboard_lvgl_detail_page_inspection_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *header_root;
    sv_dashboard_lvgl_status_glow_t header_marker;
    lv_obj_t *header_title;
    sv_dashboard_lvgl_text_roll_t header_title_roll;
    lv_obj_t *viewport;
    lv_obj_t *track;
    lv_obj_t *main_content_transition;
    lv_obj_t *main_content;
    lv_obj_t *history_content;
    lv_obj_t *context_content;
    sv_dashboard_lvgl_detail_section_header_t fixed_section_header;
    sv_dashboard_lvgl_detail_section_header_t working_section_header;
    sv_dashboard_lvgl_detail_section_header_t history_section_header;
    sv_dashboard_lvgl_detail_section_header_t context_section_header;
    lv_obj_t *section_rule;
    sv_dashboard_lvgl_step_list_t main_steps;
    sv_dashboard_lvgl_timeline_t history_timeline;
    lv_obj_t *current_marker;
    lv_obj_t *current_spinner;
    lv_obj_t *current_step;
    lv_obj_t *content_divider;
    lv_obj_t *body;
    sv_md_view_t *markdown_body;
    lv_obj_t *context;
    lv_obj_t *history_empty;
    sv_dashboard_lvgl_voice_panel_t voice;
    sv_dashboard_lvgl_scrollbar_t scrollbar;
    lv_obj_t *waiting_content;
    lv_obj_t *waiting_question;
    lv_obj_t *waiting_progress;
    lv_obj_t *waiting_done;
    lv_obj_t *waiting_done_label;
    lv_obj_t *waiting_option_container[SV_HOST_MAX_WAITING_ROWS];
    sv_dashboard_lvgl_selection_glow_t
        waiting_option_glow[SV_HOST_MAX_WAITING_ROWS];
    lv_obj_t *waiting_option_key[SV_HOST_MAX_WAITING_ROWS];
    lv_obj_t *waiting_option_checkbox[SV_HOST_MAX_WAITING_ROWS];
    lv_obj_t *waiting_option[SV_HOST_MAX_WAITING_ROWS];
    sv_dashboard_lvgl_host_focus_t host_focus;
    bool host_session_active;
    uint16_t host_dim_q16;
    sv_app_host_platform_t host_platform;
    char open_on_host_text[32];
    lv_obj_t *host_scrim;
    char header_title_text[96];
    char body_text[SV_REPLY_TEXT_MAX + 1U];
    char current_step_text[129];
    char waiting_question_text[SV_HOST_WAITING_QUESTION_MAX + 1U];
    char waiting_progress_text[12];
    char waiting_hint[64];
    bool waiting_header_fixed;
    bool waiting_has_done;
    uint8_t waiting_rendered_option_count;
    uint64_t task_id;
    sv_host_task_state_t state;
    sv_dashboard_lvgl_detail_surface_t surface;
    int32_t main_content_height;
    int32_t history_content_height;
    int32_t context_content_height;
    int32_t voice_content_height;
    int32_t document_content_height;
    sv_dashboard_lvgl_detail_document_layout_t document_layout;
    int32_t viewport_height;
    bool history_available;
    sv_dashboard_history_state_t history_state;
    bool context_available;
    int32_t scroll_y;
    uint32_t input_sequence_consumed;
    uint32_t scroll_sequence_consumed;
    uint32_t rebase_sequence_consumed;
    int32_t pending_history_rebase_delta;
    bool history_rebase_pending;
    sv_dashboard_motion_track_t scroll_motion;
    uint16_t scroll_progress_q16;
    uint64_t waiting_selected_option_id;
    uint8_t waiting_selected_option_index;
    int32_t waiting_options_start;
    int32_t waiting_first_option_bottom;
    sv_detail_waiting_option_layout_t waiting_options;
    uint8_t logical_controller_count;
    uint8_t periodic_controller_count;
    uint8_t animated_node_count;
    sv_dashboard_waiting_content_phase_t waiting_content_phase;
    uint32_t waiting_content_started_ms;
    uint32_t waiting_content_generation;
    uint32_t waiting_transition_sequence_consumed;
    uint64_t waiting_content_bound_id;
    uint64_t waiting_content_target_id;
    int32_t waiting_content_y;
    int32_t waiting_content_exit_from_y;
    lv_opa_t waiting_content_opa;
    lv_opa_t waiting_content_exit_from_opa;
    int8_t waiting_content_direction;
    bool pending_waiting_valid;
    sv_host_task_t pending_waiting_task;
    sv_detail_interaction_t pending_waiting_interaction;
    bool pending_waiting_voice_visible;
    bool full_height_viewport;
    bool document_initialized;
    sv_dashboard_detail_content_phase_t content_phase;
    uint32_t content_transition_started_ms;
    bool content_transition_swapped;
    bool pending_content_valid;
    uint64_t content_target_sequence;
    sv_host_task_t pending_content_task;
    slashvibe_working_history_t pending_working_history;
    slashvibe_working_items_t pending_working_items;
    sv_detail_interaction_t pending_detail_interaction;
    bool pending_detail_voice_visible;
    int32_t retained_section_header_y;
    bool presentation_active;
    bool presentation_entering;
    uint16_t presentation_progress_q16;
    int32_t title_root_translate_x;
    lv_opa_t title_root_opa;
    int32_t body_root_translate_x[
        SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_COUNT];
    lv_opa_t body_root_opa[
        SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_COUNT];
    sv_dashboard_lvgl_detail_page_config_t config;
} sv_dashboard_lvgl_detail_page_t;

bool sv_dashboard_lvgl_detail_page_create(
    sv_dashboard_lvgl_detail_page_t *page,
    lv_obj_t *parent,
    const sv_dashboard_lvgl_detail_page_config_t *config);
void sv_dashboard_lvgl_detail_page_render(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_dashboard_render_state_t *state,
    uint32_t now_ms,
    bool motion_visible,
    uint8_t periodic_budget,
    uint8_t logical_budget,
    uint8_t animated_budget);
void sv_dashboard_lvgl_detail_page_tick_motion(
    sv_dashboard_lvgl_detail_page_t *page,
    uint32_t now_ms,
    bool motion_visible,
    uint8_t periodic_budget,
    uint8_t logical_budget,
    uint8_t animated_budget);
void sv_dashboard_lvgl_detail_page_reset(
    sv_dashboard_lvgl_detail_page_t *page);
/* Restore the outgoing Detail styles before changing its Waiting layout. */
void sv_dashboard_lvgl_detail_page_reset_host_focus(sv_dashboard_lvgl_detail_page_t *page);
void sv_dashboard_lvgl_detail_page_prepare_enter(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_dashboard_render_state_t *state);
void sv_dashboard_lvgl_detail_page_prepare_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    bool entering);
/* The renderer owns elapsed_ms as a canonical timeline position: it rises
 * for entry and falls for exit/restoration. Detail only derives delayed
 * element phases and never creates another controller. */
void sv_dashboard_lvgl_detail_page_present_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    uint32_t elapsed_ms,
    bool entering);
void sv_dashboard_lvgl_detail_page_settle_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    bool detail_visible);
void sv_dashboard_lvgl_detail_page_deactivate(
    sv_dashboard_lvgl_detail_page_t *page);
bool sv_dashboard_lvgl_detail_page_bounds(
    const sv_dashboard_lvgl_detail_page_t *page,
    sv_detail_interaction_bounds_t *bounds);
bool sv_dashboard_lvgl_detail_page_take_history_rebase(
    sv_dashboard_lvgl_detail_page_t *page,
    int32_t *out_delta_y);
bool sv_dashboard_lvgl_detail_page_inspect(
    const sv_dashboard_lvgl_detail_page_t *page,
    sv_dashboard_lvgl_detail_page_inspection_t *out_inspection);
lv_obj_t *sv_dashboard_lvgl_detail_page_root(
    const sv_dashboard_lvgl_detail_page_t *page);
void sv_dashboard_lvgl_detail_page_stop_animations(
    sv_dashboard_lvgl_detail_page_t *page);
void sv_dashboard_lvgl_detail_page_deinit(
    sv_dashboard_lvgl_detail_page_t *page);
