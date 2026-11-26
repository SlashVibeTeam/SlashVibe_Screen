#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_app_state.h"
#include "slashvibe_dashboard_lvgl_effects.h"
#include "slashvibe_dashboard_lvgl_text_roll.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"

typedef struct {
    const lv_font_t *status;
    const lv_font_t *title;
    const lv_font_t *title_selected;
    const sv_dashboard_lvgl_status_breathing_profile_t *breathing;
    bool reduced_motion;
} sv_dashboard_lvgl_task_row_config_t;

typedef struct {
    uint64_t task_id;
    sv_host_task_state_t state;
    bool selected;
    bool animate_status;
    uint16_t focus_mix_q16;
    const char *title;
    const char *status;
} sv_dashboard_lvgl_task_row_view_t;

typedef struct {
    lv_obj_t *container;
    lv_obj_t *surface;
    sv_dashboard_lvgl_status_glow_t marker;
    sv_dashboard_lvgl_text_roll_t status_roll;
    lv_obj_t *status;
    lv_obj_t *title;
    lv_obj_t *title_selected;
    const lv_font_t *title_font;
    const lv_font_t *title_selected_font;
    lv_color_t surface_body_color;
    uint64_t task_id;
    uint8_t slot_index;
    sv_dashboard_motion_track_t position_motion;
    int32_t presented_y;
    int32_t presentation_x;
    int32_t intro_y;
    sv_host_task_state_t state;
    bool selected;
    bool presented_y_initialized;
    bool motion_suspended;
    bool reduced_motion;
    uint16_t focus_mix_q16;
    uint16_t focus_surface_mix_q16;
    uint8_t title_regular_opa;
    uint8_t title_selected_opa;
    lv_opa_t intro_opa;
    uint16_t intro_scale;
    bool presentation_x_initialized;
    bool intro_presentation_initialized;
    char status_text[16];
    char title_text[96];
} sv_dashboard_lvgl_task_row_t;

bool sv_dashboard_lvgl_task_row_create(
    sv_dashboard_lvgl_task_row_t *row,
    lv_obj_t *content_parent,
    uint8_t index,
    const sv_dashboard_lvgl_task_row_config_t *config);

void sv_dashboard_lvgl_task_row_render(
    sv_dashboard_lvgl_task_row_t *row,
    const sv_dashboard_lvgl_task_row_view_t *view,
    uint32_t now_ms);
void sv_dashboard_lvgl_task_row_step_motion(
    sv_dashboard_lvgl_task_row_t *row,
    uint32_t now_ms,
    bool marker_periodic_enabled);
bool sv_dashboard_lvgl_task_row_marker_motion_active(
    const sv_dashboard_lvgl_task_row_t *row);
void sv_dashboard_lvgl_task_row_suspend_motion(
    sv_dashboard_lvgl_task_row_t *row);
void sv_dashboard_lvgl_task_row_suspend_motion_at(
    sv_dashboard_lvgl_task_row_t *row,
    uint32_t now_ms);

void sv_dashboard_lvgl_task_row_hide(
    sv_dashboard_lvgl_task_row_t *row);

void sv_dashboard_lvgl_task_row_set_slot(
    sv_dashboard_lvgl_task_row_t *row,
    uint8_t slot_index);
void sv_dashboard_lvgl_task_row_retarget_slot(
    sv_dashboard_lvgl_task_row_t *row,
    uint8_t slot_index,
    uint32_t now_ms,
    bool animate);
void sv_dashboard_lvgl_task_row_step_position(
    sv_dashboard_lvgl_task_row_t *row,
    uint32_t now_ms);
void sv_dashboard_lvgl_task_row_settle_position(
    sv_dashboard_lvgl_task_row_t *row);
bool sv_dashboard_lvgl_task_row_position_motion_active(
    const sv_dashboard_lvgl_task_row_t *row);
int32_t sv_dashboard_lvgl_task_row_presented_y(
    const sv_dashboard_lvgl_task_row_t *row);
void sv_dashboard_lvgl_task_row_present_horizontal_offset(
    sv_dashboard_lvgl_task_row_t *row,
    int32_t offset_x);
void sv_dashboard_lvgl_task_row_present_intro(
    sv_dashboard_lvgl_task_row_t *row,
    int32_t offset_y,
    lv_opa_t opacity,
    uint16_t scale);
void sv_dashboard_lvgl_task_row_settle_intro(
    sv_dashboard_lvgl_task_row_t *row);

void sv_dashboard_lvgl_task_row_deinit(
    sv_dashboard_lvgl_task_row_t *row);
