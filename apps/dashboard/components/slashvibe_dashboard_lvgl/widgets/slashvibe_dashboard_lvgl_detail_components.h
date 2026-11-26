#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_app_state.h"
#include "slashvibe_dashboard_lvgl_effects.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    lv_obj_t *root;
    lv_obj_t *marker[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX];
    lv_obj_t *label[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX];
    char label_text[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX]
                   [SLASHVIBE_WORKING_MESSAGE_TEXT_MAX + 1U];
    uint8_t marker_kind[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX];
    int32_t width;
    int32_t row_step;
    uint8_t capacity;
} sv_dashboard_lvgl_step_list_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *line[3];
    sv_dashboard_lvgl_status_glow_t halo[2];
    lv_obj_t *marker[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX];
    lv_obj_t *age[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX];
    lv_obj_t *label[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX];
    char age_text[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX][8];
    char label_text[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX]
                   [SLASHVIBE_WORKING_MESSAGE_TEXT_MAX + 1U];
    int32_t width;
    int32_t row_height;
    int32_t section_top[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX];
    int32_t section_height[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX];
    uint32_t section_key[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX];
    int32_t content_height;
    lv_color_t active_color;
    uint8_t capacity;
    uint8_t count;
    int8_t active_index;
    bool active_color_initialized;
    bool wrap;
} sv_dashboard_lvgl_timeline_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *track;
    lv_obj_t *thumb;
    int32_t track_height;
} sv_dashboard_lvgl_scrollbar_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *halo;
    lv_obj_t *ring;
    lv_obj_t *core;
    lv_obj_t *phase;
    lv_obj_t *transcript;
    char phase_text[32];
    char transcript_text[SV_APP_VOICE_TRANSCRIPT_MAX + 1U];
    sv_host_voice_phase_t voice_phase;
    uint32_t motion_started_ms;
    bool reduced_motion;
    bool initialized;
} sv_dashboard_lvgl_voice_panel_t;

bool sv_dashboard_lvgl_step_list_create(
    sv_dashboard_lvgl_step_list_t *steps,
    lv_obj_t *parent,
    const lv_font_t *font,
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t row_step,
    uint8_t capacity);
int32_t sv_dashboard_lvgl_step_list_render(
    sv_dashboard_lvgl_step_list_t *steps,
    const slashvibe_working_history_t *history,
    uint8_t maximum_rows);
int32_t sv_dashboard_lvgl_step_list_render_working_items(
    sv_dashboard_lvgl_step_list_t *steps,
    const slashvibe_working_items_t *items,
    uint8_t maximum_rows);
void sv_dashboard_lvgl_step_list_set_hidden(
    sv_dashboard_lvgl_step_list_t *steps,
    bool hidden);

bool sv_dashboard_lvgl_timeline_create(
    sv_dashboard_lvgl_timeline_t *timeline,
    lv_obj_t *parent,
    const lv_font_t *meta_font,
    const lv_font_t *font,
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t row_height,
    uint8_t capacity,
    bool wrap);
int32_t sv_dashboard_lvgl_timeline_render(
    sv_dashboard_lvgl_timeline_t *timeline,
    const slashvibe_working_history_t *history,
    uint8_t maximum_rows,
    bool preserve_reading_context,
    int32_t *out_rebase_delta);
void sv_dashboard_lvgl_timeline_set_active(
    sv_dashboard_lvgl_timeline_t *timeline,
    int8_t active_index,
    lv_color_t active_color,
    bool animate);
void sv_dashboard_lvgl_timeline_set_hidden(
    sv_dashboard_lvgl_timeline_t *timeline,
    bool hidden);
void sv_dashboard_lvgl_timeline_set_y(
    sv_dashboard_lvgl_timeline_t *timeline,
    int32_t y);

bool sv_dashboard_lvgl_scrollbar_create(
    sv_dashboard_lvgl_scrollbar_t *scrollbar,
    lv_obj_t *parent,
    int32_t x,
    int32_t y,
    int32_t height);
void sv_dashboard_lvgl_scrollbar_set(
    sv_dashboard_lvgl_scrollbar_t *scrollbar,
    int32_t scroll_y,
    int32_t content_height,
    int32_t viewport_height,
    lv_color_t color);

bool sv_dashboard_lvgl_voice_panel_create(
    sv_dashboard_lvgl_voice_panel_t *panel,
    lv_obj_t *parent,
    const lv_font_t *phase_font,
    const lv_font_t *body_font,
    int32_t width);
int32_t sv_dashboard_lvgl_voice_panel_render(
    sv_dashboard_lvgl_voice_panel_t *panel,
    sv_host_voice_phase_t phase,
    const char *transcript,
    bool reduced_motion,
    uint32_t now_ms);
void sv_dashboard_lvgl_voice_panel_step(
    sv_dashboard_lvgl_voice_panel_t *panel,
    uint32_t now_ms,
    bool periodic_enabled);
bool sv_dashboard_lvgl_voice_panel_motion_active(
    const sv_dashboard_lvgl_voice_panel_t *panel);
void sv_dashboard_lvgl_voice_panel_set_hidden(
    sv_dashboard_lvgl_voice_panel_t *panel,
    bool hidden);

#ifdef __cplusplus
}
#endif
