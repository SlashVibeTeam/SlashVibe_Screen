#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "sv_system_ota_presentation.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const lv_font_t *title_font;
    const lv_font_t *status_font;
    const lv_font_t *percent_font;
} sv_system_ota_config_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *wordmark;
    lv_obj_t *title;
    lv_obj_t *status;
    lv_obj_t *bar;
    lv_obj_t *percent;
    sv_system_ota_config_t config;
    char title_text[SV_SYSTEM_OTA_TITLE_TEXT_MAX];
    char status_text[SV_SYSTEM_OTA_STATUS_TEXT_MAX];
    char percent_text[SV_SYSTEM_OTA_PERCENT_TEXT_MAX];
    int16_t last_percent;
    bool active;
    bool initialized;
} sv_system_ota_t;

bool sv_system_ota_init(
    sv_system_ota_t *view,
    lv_obj_t *parent,
    const sv_system_ota_config_t *config);
bool sv_system_ota_render(
    sv_system_ota_t *view,
    const sv_system_ota_presentation_t *presentation);
void sv_system_ota_hide(sv_system_ota_t *view);
void sv_system_ota_destroy(sv_system_ota_t *view);

#ifdef __cplusplus
}
#endif
