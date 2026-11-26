#pragma once

#include <string.h>

#include "../slashvibe_dashboard_lvgl_detail_page.h"
#include "../../internal/slashvibe_dashboard_lvgl_style_catalog.h"

static inline void sv_detail_surface_set_hidden(lv_obj_t *object, bool hidden)
{
    if(object == NULL) return;
    if(hidden) lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
}

static inline const lv_font_t *sv_detail_surface_font(
    const lv_font_t *font)
{
    return font != NULL ? font : LV_FONT_DEFAULT;
}

static inline void sv_detail_surface_set_label_font(
    lv_obj_t *label,
    const lv_font_t *font)
{
    if(label != NULL) {
        lv_obj_set_style_text_font(label, sv_detail_surface_font(font), 0);
    }
}

static inline bool sv_detail_surface_cache_text(
    char *cache,
    size_t capacity,
    const char *text)
{
    if(cache == NULL || capacity == 0U) return false;
    if(text == NULL) text = "";
    if(strcmp(cache, text) == 0) return false;
    size_t length = strlen(text);
    if(length >= capacity) length = capacity - 1U;
    memcpy(cache, text, length);
    cache[length] = '\0';
    return true;
}

static inline void sv_detail_surface_set_cached_label(
    lv_obj_t *label,
    char *cache,
    size_t capacity,
    const char *text)
{
    if(label != NULL &&
       sv_detail_surface_cache_text(cache, capacity, text)) {
        lv_label_set_text(label, cache);
    }
}

static inline lv_color_t sv_detail_surface_status_color(
    sv_host_task_state_t state)
{
    switch(state) {
    case SV_HOST_TASK_RUN:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WORKING);
    case SV_HOST_TASK_CHECK:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_DONE);
    case SV_HOST_TASK_INPUT:
    case SV_HOST_TASK_APPROVE:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WAITING);
    case SV_HOST_TASK_ERROR:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ERROR);
    case SV_HOST_TASK_IDLE:
    case SV_HOST_TASK_UNKNOWN:
    default:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_IDLE);
    }
}
