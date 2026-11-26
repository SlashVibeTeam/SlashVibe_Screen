#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_dashboard_lvgl.h"

enum { SV_DASHBOARD_DIAGNOSTICS_ROW_COUNT = 6 };

typedef struct {
    lv_obj_t *container;
    lv_obj_t *label;
    lv_obj_t *value_box;
    lv_obj_t *value;
    char value_text[SV_DIAGNOSTICS_VALUE_MAX];
} sv_dashboard_lvgl_diagnostics_row_t;

typedef struct {
    lv_obj_t *root;
    sv_dashboard_lvgl_diagnostics_row_t rows[SV_DASHBOARD_DIAGNOSTICS_ROW_COUNT];
    const lv_font_t *title_font;
    const lv_font_t *label_font;
    const lv_font_t *value_font;
    uint32_t revision;
} sv_dashboard_lvgl_diagnostics_page_t;

bool sv_dashboard_lvgl_diagnostics_page_create(
    sv_dashboard_lvgl_diagnostics_page_t *page,
    lv_obj_t *parent,
    const lv_font_t *title_font,
    const lv_font_t *label_font,
    const lv_font_t *value_font);
void sv_dashboard_lvgl_diagnostics_page_render(
    sv_dashboard_lvgl_diagnostics_page_t *page,
    const sv_diagnostics_projection_t *presentation);
lv_obj_t *sv_dashboard_lvgl_diagnostics_page_root(
    const sv_dashboard_lvgl_diagnostics_page_t *page);
void sv_dashboard_lvgl_diagnostics_page_deinit(
    sv_dashboard_lvgl_diagnostics_page_t *page);
