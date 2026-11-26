#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_dashboard_lvgl_profiles.h"

typedef struct {
    lv_obj_t *root;
    lv_obj_t *halo;
    lv_obj_t *core;
    int32_t center_x;
    int32_t center_y;
    uint16_t halo_scale;
    uint16_t core_scale;
    lv_opa_t breath_level;
    lv_opa_t breath_min;
    lv_opa_t breath_max;
    lv_opa_t breath_rest;
    uint32_t breath_period_ms;
    uint32_t breath_elapsed_ms;
    uint32_t breath_last_ms;
    uint8_t breath_repeat_count;
    bool breath_clock_initialized;
    bool breath_active;
    bool breath_reduced_motion;
} sv_dashboard_lvgl_status_glow_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *far_halo;
    lv_obj_t *halo;
    lv_obj_t *mid_halo;
    lv_obj_t *near_halo;
    lv_obj_t *inner_halo;
    lv_obj_t *edge;
    lv_obj_t *gradient_top;
    lv_obj_t *gradient_bottom;
    lv_obj_t *left_corner_clip;
    lv_obj_t *left_corner_edge;
    lv_obj_t *highlight;
    lv_opa_t halo_opa;
    int32_t radius;
    sv_dashboard_lvgl_selection_glow_profile_t profile;
    uint32_t motion_elapsed_ms;
    uint32_t motion_last_ms;
    bool motion_clock_initialized;
    bool reduced_motion;
    bool selected;
    bool transfer_active;
} sv_dashboard_lvgl_selection_glow_t;

bool sv_dashboard_lvgl_status_glow_create_centered(
    sv_dashboard_lvgl_status_glow_t *glow,
    lv_obj_t *parent,
    int32_t center_x,
    int32_t center_y);
void sv_dashboard_lvgl_status_glow_set_center(
    sv_dashboard_lvgl_status_glow_t *glow,
    int32_t center_x,
    int32_t center_y);
void sv_dashboard_lvgl_status_glow_set_scale(
    sv_dashboard_lvgl_status_glow_t *glow,
    uint16_t halo_scale,
    uint16_t core_scale);
void sv_dashboard_lvgl_status_glow_set_color(
    sv_dashboard_lvgl_status_glow_t *glow,
    lv_color_t color);
/* Transient deformation relative to the configured halo/core scales.
 * 256 means 1x. Caller owns the timeline; do not step breathing concurrently.
 * Passing 256,256,255 restores the regular two-layer status lamp. */
void sv_dashboard_lvgl_status_glow_set_deformation(
    sv_dashboard_lvgl_status_glow_t *glow,
    uint16_t scale_x_q8, uint16_t scale_y_q8, lv_opa_t opacity);
void sv_dashboard_lvgl_status_glow_configure_breathing(
    sv_dashboard_lvgl_status_glow_t *glow,
    const sv_dashboard_lvgl_status_breathing_profile_t *profile,
    uint8_t row_index,
    bool reduced_motion);
void sv_dashboard_lvgl_status_glow_start(
    sv_dashboard_lvgl_status_glow_t *glow,
    uint32_t period_ms,
    uint8_t repeat_count,
    lv_opa_t min_halo_opa,
    lv_opa_t max_halo_opa,
    uint32_t now_ms);
void sv_dashboard_lvgl_status_glow_stop(
    sv_dashboard_lvgl_status_glow_t *glow);
void sv_dashboard_lvgl_status_glow_step(
    sv_dashboard_lvgl_status_glow_t *glow,
    uint32_t now_ms,
    bool periodic_enabled);
bool sv_dashboard_lvgl_status_glow_is_active(
    const sv_dashboard_lvgl_status_glow_t *glow);

bool sv_dashboard_lvgl_selection_glow_create(
    sv_dashboard_lvgl_selection_glow_t *glow,
    lv_obj_t *parent,
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t height,
    int32_t radius);
void sv_dashboard_lvgl_selection_glow_set_color(
    sv_dashboard_lvgl_selection_glow_t *glow,
    lv_color_t color);
void sv_dashboard_lvgl_selection_glow_configure_motion(
    sv_dashboard_lvgl_selection_glow_t *glow,
    const sv_dashboard_lvgl_selection_glow_profile_t *profile,
    bool reduced_motion);
void sv_dashboard_lvgl_selection_glow_set_selected(
    sv_dashboard_lvgl_selection_glow_t *glow,
    bool selected);
void sv_dashboard_lvgl_selection_glow_set_selected_at(
    sv_dashboard_lvgl_selection_glow_t *glow,
    bool selected,
    uint32_t now_ms);
void sv_dashboard_lvgl_selection_glow_set_transfer_active(
    sv_dashboard_lvgl_selection_glow_t *glow,
    bool active);
void sv_dashboard_lvgl_selection_glow_step(
    sv_dashboard_lvgl_selection_glow_t *glow,
    uint32_t now_ms,
    bool periodic_enabled);
bool sv_dashboard_lvgl_selection_glow_is_active(
    const sv_dashboard_lvgl_selection_glow_t *glow);
