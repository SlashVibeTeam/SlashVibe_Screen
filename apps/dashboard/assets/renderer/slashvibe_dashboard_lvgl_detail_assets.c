#include "slashvibe_dashboard_lvgl_detail_assets.h"

LV_IMAGE_DECLARE(slashvibe_img_detail_step_check_22x23);
LV_IMAGE_DECLARE(slashvibe_img_detail_progress_ring_24);
LV_IMAGE_DECLARE(slashvibe_img_detail_history_arrow_14x19);

const lv_image_dsc_t *sv_dashboard_lvgl_detail_step_asset(
    sv_dashboard_lvgl_detail_step_kind_t kind)
{
    switch(kind) {
    case SV_DASHBOARD_LVGL_DETAIL_STEP_FIRST:
    case SV_DASHBOARD_LVGL_DETAIL_STEP_REPEAT:
    case SV_DASHBOARD_LVGL_DETAIL_STEP_ACTIVE:
    default:
        /* All three archived SVGs currently rasterize byte-identically. */
        return &slashvibe_img_detail_step_check_22x23;
    }
}

const lv_image_dsc_t *sv_dashboard_lvgl_detail_progress_asset(void)
{
    return &slashvibe_img_detail_progress_ring_24;
}

const lv_image_dsc_t *sv_dashboard_lvgl_detail_history_affordance_asset(void)
{
    return &slashvibe_img_detail_history_arrow_14x19;
}
