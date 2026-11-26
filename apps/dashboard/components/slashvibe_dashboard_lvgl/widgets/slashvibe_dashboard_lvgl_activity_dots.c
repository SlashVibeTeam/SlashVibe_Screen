#include "slashvibe_dashboard_lvgl_activity_dots.h"

#include <stddef.h>
#include <string.h>

#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"

static void set_visible_count(sv_dashboard_lvgl_activity_dots_t *dots,
                              uint8_t visible_count)
{
    if(dots == NULL) return;
    if(visible_count > SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT) {
        visible_count = SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT;
    }
    if(dots->visibility_initialized &&
       dots->visible_count == visible_count) return;
    dots->visible_count = visible_count;
    dots->visibility_initialized = true;
    for(uint8_t index = 0U;
        index < SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT;
        ++index) {
        if(dots->dot[index] == NULL) continue;
        if(index < visible_count) {
            lv_obj_clear_flag(dots->dot[index], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(dots->dot[index], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

bool sv_dashboard_lvgl_activity_dots_create(
    sv_dashboard_lvgl_activity_dots_t *dots,
    lv_obj_t *parent,
    const lv_font_t *font,
    lv_color_t color,
    bool reduced_motion)
{
    if(dots == NULL || parent == NULL) return false;
    memset(dots, 0, sizeof(*dots));
    dots->reduced_motion = reduced_motion;
    dots->root = sv_lvgl_create(
        parent, SV_LVGL_CREATE_OBJECT);
    if(dots->root == NULL) return false;
    lv_obj_remove_style_all(dots->root);
    lv_obj_clear_flag(dots->root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(dots->root,
                    SV_DASHBOARD_LVGL_ACTIVITY_DOTS_W,
                    SV_DASHBOARD_LVGL_ACTIVITY_DOTS_H);

    for(uint8_t index = 0U;
        index < SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT;
        ++index) {
        dots->dot[index] = sv_lvgl_create(
            dots->root, SV_LVGL_CREATE_LABEL);
        if(dots->dot[index] == NULL) return false;
        lv_obj_remove_style_all(dots->dot[index]);
        lv_obj_set_pos(dots->dot[index],
                       index * SV_DASHBOARD_LVGL_ACTIVITY_DOT_SLOT_W,
                       0);
        lv_obj_set_size(dots->dot[index],
                        SV_DASHBOARD_LVGL_ACTIVITY_DOT_SLOT_W,
                        SV_DASHBOARD_LVGL_ACTIVITY_DOTS_H);
        lv_obj_set_style_text_align(
            dots->dot[index], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(dots->dot[index], color, 0);
        lv_obj_set_style_text_font(
            dots->dot[index], font != NULL ? font : LV_FONT_DEFAULT, 0);
        lv_label_set_text(dots->dot[index], ".");
    }
    set_visible_count(dots, 0U);
    return true;
}

void sv_dashboard_lvgl_activity_dots_set_position(
    sv_dashboard_lvgl_activity_dots_t *dots,
    int32_t x,
    int32_t y)
{
    if(dots == NULL || dots->root == NULL) return;
    lv_obj_set_pos(dots->root, x, y);
}

void sv_dashboard_lvgl_activity_dots_set_active(
    sv_dashboard_lvgl_activity_dots_t *dots,
    bool active,
    bool motion_enabled,
    bool restart,
    uint32_t now_ms)
{
    if(dots == NULL || dots->root == NULL) return;
    if(!active) {
        dots->active = false;
        dots->motion_enabled = false;
        set_visible_count(dots, 0U);
        return;
    }
    if(!dots->active || restart) dots->started_ms = now_ms;
    dots->active = true;
    dots->motion_enabled = motion_enabled;
    if(dots->reduced_motion || !motion_enabled) {
        set_visible_count(dots, SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT);
        return;
    }
    sv_dashboard_lvgl_activity_dots_step(dots, now_ms);
}

void sv_dashboard_lvgl_activity_dots_step(
    sv_dashboard_lvgl_activity_dots_t *dots,
    uint32_t now_ms)
{
    if(dots == NULL || !dots->active) return;
    if(dots->reduced_motion || !dots->motion_enabled) {
        set_visible_count(dots, SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT);
        return;
    }
    uint32_t elapsed = (now_ms - dots->started_ms) %
                       SV_DASHBOARD_MOTION_ACTIVITY_DOTS_PERIOD_MS;
    uint8_t visible_count = (uint8_t)(
        elapsed / SV_DASHBOARD_MOTION_ACTIVITY_DOTS_STEP_MS + 1U);
    if(visible_count > SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT) {
        visible_count = SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT;
    }
    set_visible_count(dots, visible_count);
}

uint8_t sv_dashboard_lvgl_activity_dots_visible_count(
    const sv_dashboard_lvgl_activity_dots_t *dots)
{
    return dots != NULL ? dots->visible_count : 0U;
}

void sv_dashboard_lvgl_activity_dots_deinit(
    sv_dashboard_lvgl_activity_dots_t *dots)
{
    if(dots == NULL) return;
    memset(dots, 0, sizeof(*dots));
}
