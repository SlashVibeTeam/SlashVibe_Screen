#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

enum {
    SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT = 3,
};

typedef struct {
    lv_obj_t *root;
    lv_obj_t *dot[SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT];
    uint32_t started_ms;
    uint8_t visible_count;
    bool active;
    bool motion_enabled;
    bool reduced_motion;
    bool visibility_initialized;
} sv_dashboard_lvgl_activity_dots_t;

bool sv_dashboard_lvgl_activity_dots_create(
    sv_dashboard_lvgl_activity_dots_t *dots,
    lv_obj_t *parent,
    const lv_font_t *font,
    lv_color_t color,
    bool reduced_motion);
void sv_dashboard_lvgl_activity_dots_set_position(
    sv_dashboard_lvgl_activity_dots_t *dots,
    int32_t x,
    int32_t y);
void sv_dashboard_lvgl_activity_dots_set_active(
    sv_dashboard_lvgl_activity_dots_t *dots,
    bool active,
    bool motion_enabled,
    bool restart,
    uint32_t now_ms);
void sv_dashboard_lvgl_activity_dots_step(
    sv_dashboard_lvgl_activity_dots_t *dots,
    uint32_t now_ms);
uint8_t sv_dashboard_lvgl_activity_dots_visible_count(
    const sv_dashboard_lvgl_activity_dots_t *dots);
void sv_dashboard_lvgl_activity_dots_deinit(
    sv_dashboard_lvgl_activity_dots_t *dots);
