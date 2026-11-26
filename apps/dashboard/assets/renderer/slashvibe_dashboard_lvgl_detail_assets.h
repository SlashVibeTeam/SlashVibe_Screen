#pragma once

#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SV_DASHBOARD_LVGL_DETAIL_STEP_FIRST = 0,
    SV_DASHBOARD_LVGL_DETAIL_STEP_REPEAT,
    SV_DASHBOARD_LVGL_DETAIL_STEP_ACTIVE,
} sv_dashboard_lvgl_detail_step_kind_t;

/* Detail widgets resolve semantic roles rather than generated symbols. */
const lv_image_dsc_t *sv_dashboard_lvgl_detail_step_asset(
    sv_dashboard_lvgl_detail_step_kind_t kind);
const lv_image_dsc_t *sv_dashboard_lvgl_detail_progress_asset(void);
const lv_image_dsc_t *sv_dashboard_lvgl_detail_history_affordance_asset(void);

#ifdef __cplusplus
}
#endif
