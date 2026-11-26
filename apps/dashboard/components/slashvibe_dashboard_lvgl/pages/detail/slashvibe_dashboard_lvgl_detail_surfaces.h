#pragma once

#include "../slashvibe_dashboard_lvgl_detail_page.h"

bool sv_dashboard_lvgl_detail_main_is_loading(const sv_host_task_t *task);
void sv_dashboard_lvgl_detail_main_render(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task,
    const sv_detail_interaction_t *interaction);
void sv_dashboard_lvgl_detail_history_update_reading_marker(
    sv_dashboard_lvgl_detail_page_t *page,
    int32_t history_scroll_y);
void sv_dashboard_lvgl_detail_voice_render(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_dashboard_render_state_t *state,
    uint32_t now_ms);
