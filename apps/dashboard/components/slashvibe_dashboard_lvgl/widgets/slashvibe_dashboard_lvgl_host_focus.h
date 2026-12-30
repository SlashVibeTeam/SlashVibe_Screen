#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_dashboard_lvgl_effects.h"
#include "slashvibe_dashboard_lvgl_profiles.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Host focus hint: shown while the joystick controls a Mac session.
 *
 * A static conversation outline replaces the Detail scrollbar along the right
 * edge. A 5:3 focus frame, drawn with the shared selection glow, marks the
 * part of the outline the joystick is on. Entering, the scrollbar thumb
 * shrinks to the frame row and then grows left into the frame while the
 * outline fades in. Exiting plays the reverse. The outline is a demo fixture;
 * it does not mirror the Mac window. */

typedef enum {
    SV_DASHBOARD_LVGL_HOST_FOCUS_HIDDEN = 0,
    SV_DASHBOARD_LVGL_HOST_FOCUS_ENTERING,
    SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN,
    SV_DASHBOARD_LVGL_HOST_FOCUS_EXITING,
} sv_dashboard_lvgl_host_focus_phase_t;

typedef struct {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} sv_dashboard_lvgl_host_focus_rect_t;

typedef struct {
    lv_obj_t *mask;
    lv_obj_t *lines;
    lv_obj_t *lens;
    lv_obj_t *lens_lines;
    lv_obj_t *morph;
    sv_dashboard_lvgl_selection_glow_t frame;
    sv_dashboard_lvgl_host_focus_rect_t origin;
    sv_dashboard_lvgl_host_focus_phase_t phase;
    lv_color_t color;
    int32_t frame_y;
    int32_t lines_offset;
    uint32_t started_ms;
    uint16_t dim_q16;
    bool reduced_motion;
} sv_dashboard_lvgl_host_focus_t;

bool sv_dashboard_lvgl_host_focus_create(
    sv_dashboard_lvgl_host_focus_t *focus,
    lv_obj_t *parent,
    const sv_dashboard_lvgl_selection_glow_profile_t *glow_profile,
    bool reduced_motion);
void sv_dashboard_lvgl_host_focus_set_color(
    sv_dashboard_lvgl_host_focus_t *focus,
    lv_color_t color);
/* Move the frame to y_px below the top of its travel and scroll the outline
 * down by scroll_px. Hold moves arrive every frame, so this draws at once. */
void sv_dashboard_lvgl_host_focus_set_position(
    sv_dashboard_lvgl_host_focus_t *focus,
    int32_t y_px,
    int32_t scroll_px);
/* Start the enter or exit motion. origin is the scrollbar thumb the frame
 * grows from and shrinks back into, in parent coordinates. */
void sv_dashboard_lvgl_host_focus_set_active(
    sv_dashboard_lvgl_host_focus_t *focus,
    bool active,
    const sv_dashboard_lvgl_host_focus_rect_t *origin,
    uint32_t now_ms);
/* Advance the motion. Returns true while the motion is running. */
bool sv_dashboard_lvgl_host_focus_step(
    sv_dashboard_lvgl_host_focus_t *focus,
    uint32_t now_ms);
/* Jump to the end of a running motion. */
void sv_dashboard_lvgl_host_focus_settle(
    sv_dashboard_lvgl_host_focus_t *focus);
/* Hide immediately without motion. */
void sv_dashboard_lvgl_host_focus_reset(
    sv_dashboard_lvgl_host_focus_t *focus);
bool sv_dashboard_lvgl_host_focus_is_active(
    const sv_dashboard_lvgl_host_focus_t *focus);
bool sv_dashboard_lvgl_host_focus_is_visible(
    const sv_dashboard_lvgl_host_focus_t *focus);
bool sv_dashboard_lvgl_host_focus_is_animating(
    const sv_dashboard_lvgl_host_focus_t *focus);
/* 0 keeps the Detail content as is; 65535 means fully dimmed. */
uint16_t sv_dashboard_lvgl_host_focus_dim_q16(
    const sv_dashboard_lvgl_host_focus_t *focus);

#ifdef __cplusplus
}
#endif
