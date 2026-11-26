#pragma once

#include "lvgl.h"

typedef struct {
    const lv_font_t *provider;
    const lv_font_t *provider_value;
    const lv_font_t *provider_badge;
    const lv_font_t *provider_metric;
    const lv_font_t *token_value;
    const lv_font_t *token_value_medium;
    const lv_font_t *token_value_small;
    const lv_font_t *status;
    const lv_font_t *title;
    const lv_font_t *title_selected;
    const lv_font_t *detail_title;
    const lv_font_t *detail_header;
    const lv_font_t *detail_status;
    const lv_font_t *detail_meta;
    const lv_font_t *detail_body;
    const lv_font_t *detail_step;
    const lv_font_t *detail_current_step;
    const lv_font_t *detail_output;
    const lv_font_t *detail_history_meta;
    const lv_font_t *detail_history_body;
} sv_dashboard_lvgl_font_catalog_t;
