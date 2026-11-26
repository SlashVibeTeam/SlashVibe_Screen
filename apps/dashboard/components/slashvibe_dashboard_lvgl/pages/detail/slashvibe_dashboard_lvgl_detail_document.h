#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SV_DASHBOARD_DETAIL_DOCUMENT_CONTEXT = 0,
    SV_DASHBOARD_DETAIL_DOCUMENT_HISTORY,
    SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY,
    SV_DASHBOARD_DETAIL_DOCUMENT_VOICE,
    SV_DASHBOARD_DETAIL_DOCUMENT_SECTION_COUNT,
} sv_dashboard_lvgl_detail_document_section_t;

typedef struct {
    bool visible[SV_DASHBOARD_DETAIL_DOCUMENT_SECTION_COUNT];
    int32_t height[SV_DASHBOARD_DETAIL_DOCUMENT_SECTION_COUNT];
    int32_t viewport_height;
} sv_dashboard_lvgl_detail_document_input_t;

typedef struct {
    int32_t y[SV_DASHBOARD_DETAIL_DOCUMENT_SECTION_COUNT];
    int32_t height[SV_DASHBOARD_DETAIL_DOCUMENT_SECTION_COUNT];
    bool visible[SV_DASHBOARD_DETAIL_DOCUMENT_SECTION_COUNT];
    int32_t content_height;
} sv_dashboard_lvgl_detail_document_layout_t;

void sv_dashboard_lvgl_detail_document_layout(
    const sv_dashboard_lvgl_detail_document_input_t *input,
    sv_dashboard_lvgl_detail_document_layout_t *layout);
