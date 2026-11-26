#pragma once

#include "lvgl.h"

typedef enum {
    SV_LVGL_CREATE_OBJECT = 0,
    SV_LVGL_CREATE_LABEL,
    SV_LVGL_CREATE_IMAGE,
    SV_LVGL_CREATE_BAR,
    SV_LVGL_CREATE_ARC,
} sv_lvgl_create_kind_t;

#if defined(SV_SYSTEM_LVGL_FAULT_TEST)
lv_obj_t *sv_lvgl_test_create(
    lv_obj_t *parent,
    sv_lvgl_create_kind_t kind);
#endif

static inline lv_obj_t *sv_lvgl_create(
    lv_obj_t *parent,
    sv_lvgl_create_kind_t kind)
{
#if defined(SV_SYSTEM_LVGL_FAULT_TEST)
    return sv_lvgl_test_create(parent, kind);
#else
    switch(kind) {
    case SV_LVGL_CREATE_LABEL:
        return lv_label_create(parent);
    case SV_LVGL_CREATE_IMAGE:
        return lv_image_create(parent);
    case SV_LVGL_CREATE_BAR:
        return lv_bar_create(parent);
    case SV_LVGL_CREATE_ARC:
        return lv_arc_create(parent);
    case SV_LVGL_CREATE_OBJECT:
    default:
        return lv_obj_create(parent);
    }
#endif
}
