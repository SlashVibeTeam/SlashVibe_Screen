#pragma once

#include <stdint.h>

/* The page shares a fixed boundary with the global recording layer; the recording lifecycle does not allow for an expanded display bar. */
enum {
    SV_DASHBOARD_LVGL_HEADER_H = 63,
    SV_DASHBOARD_LVGL_DETAIL_HEADER_H = SV_DASHBOARD_LVGL_HEADER_H,
};

/* Center according to the actual font line height or image height; the odd and even sizes will have a maximum half-pixel rounding error. */
static inline int32_t sv_dashboard_lvgl_header_center_y(int32_t item_height)
{
    return item_height < SV_DASHBOARD_LVGL_HEADER_H ?
        (SV_DASHBOARD_LVGL_HEADER_H - item_height) / 2 : 0;
}
