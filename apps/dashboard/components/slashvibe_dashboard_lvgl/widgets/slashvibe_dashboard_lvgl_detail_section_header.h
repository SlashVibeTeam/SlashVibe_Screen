#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#include "slashvibe_dashboard_lvgl_activity_dots.h"
#include "slashvibe_dashboard_lvgl_text_roll.h"

typedef struct {
    const lv_font_t *title_font;
    const lv_font_t *meta_font;
    bool with_activity;
    bool with_history_affordance;
    bool reduced_motion;
} sv_dashboard_lvgl_detail_section_header_config_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *title;
    sv_dashboard_lvgl_text_roll_t title_roll;
    lv_obj_t *meta;
    lv_obj_t *history_affordance;
    sv_dashboard_lvgl_activity_dots_t activity;
    char title_text[32];
    char meta_text[64];
    char pending_meta_text[64];
    bool meta_transition_pending;
    bool meta_transition_swapped;
    bool with_activity;
    bool reduced_motion;
} sv_dashboard_lvgl_detail_section_header_t;

bool sv_dashboard_lvgl_detail_section_header_create(
    sv_dashboard_lvgl_detail_section_header_t *header,
    lv_obj_t *parent,
    int32_t x,
    int32_t y,
    int32_t width,
    const sv_dashboard_lvgl_detail_section_header_config_t *config);
void sv_dashboard_lvgl_detail_section_header_render(
    sv_dashboard_lvgl_detail_section_header_t *header,
    const char *title,
    const char *meta,
    lv_color_t title_color,
    const lv_font_t *meta_font,
    uint32_t now_ms,
    bool animate_title);
void sv_dashboard_lvgl_detail_section_header_set_hidden(
    sv_dashboard_lvgl_detail_section_header_t *header,
    bool hidden);
void sv_dashboard_lvgl_detail_section_header_set_activity(
    sv_dashboard_lvgl_detail_section_header_t *header,
    bool active,
    bool motion_enabled,
    bool restart,
    uint32_t now_ms);
void sv_dashboard_lvgl_detail_section_header_tick_activity(
    sv_dashboard_lvgl_detail_section_header_t *header,
    uint32_t now_ms,
    bool periodic_enabled);
bool sv_dashboard_lvgl_detail_section_header_activity_motion_active(
    const sv_dashboard_lvgl_detail_section_header_t *header);
uint8_t sv_dashboard_lvgl_detail_section_header_activity_count(
    const sv_dashboard_lvgl_detail_section_header_t *header);
void sv_dashboard_lvgl_detail_section_header_deinit(
    sv_dashboard_lvgl_detail_section_header_t *header);
