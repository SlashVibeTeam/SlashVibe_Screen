#pragma once

#include "lvgl.h"
#include "slashvibe_ui_resource_health.h"

#ifdef __cplusplus
extern "C" {
#endif

const lv_font_t *sv_ui_font_with_cjk_fallback(const lv_font_t *primary);
const lv_font_t *sv_ui_font_with_mission_cjk_fallback(
    const lv_font_t *primary);
const lv_font_t *sv_ui_font_with_mission_cjk_bold_fallback(
    const lv_font_t *primary);
const lv_font_t *sv_ui_cjk_font(void);
bool sv_ui_font_assets_ready(void);
const char *sv_ui_font_assets_partition(void);
sv_ui_resource_health_t sv_ui_font_assets_health(void);

#ifdef __cplusplus
}
#endif
