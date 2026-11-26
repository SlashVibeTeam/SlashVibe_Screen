#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#define SV_DASHBOARD_TEXT_ROLL_MAX_CHARS 48
typedef struct {
    lv_obj_t *root;
    lv_obj_t *current;
    lv_obj_t *incoming;
    lv_obj_t *current_chars[SV_DASHBOARD_TEXT_ROLL_MAX_CHARS];
    lv_obj_t *incoming_chars[SV_DASHBOARD_TEXT_ROLL_MAX_CHARS];
    const lv_font_t *font;
    int32_t width;
    int32_t height;
    lv_color_t current_color;
    lv_color_t incoming_color;
    char current_text[96];
    char incoming_text[96];
    uint32_t started_ms;
    uint32_t duration_ms;
    uint32_t stagger_ms;
    uint8_t allocated_char_count;
    uint8_t current_count;
    uint8_t incoming_count;
    bool initialized;
    bool active;
} sv_dashboard_lvgl_text_roll_t;

bool sv_dashboard_lvgl_text_roll_create(
    sv_dashboard_lvgl_text_roll_t *roll,
    lv_obj_t *parent,
    const lv_font_t *font,
    int32_t width,
    int32_t height);
void sv_dashboard_lvgl_text_roll_set(
    sv_dashboard_lvgl_text_roll_t *roll,
    const char *text,
    lv_color_t color,
    uint32_t now_ms,
    bool animate);
void sv_dashboard_lvgl_text_roll_step(
    sv_dashboard_lvgl_text_roll_t *roll,
    uint32_t now_ms);
void sv_dashboard_lvgl_text_roll_stop(
    sv_dashboard_lvgl_text_roll_t *roll,
    uint32_t now_ms);
bool sv_dashboard_lvgl_text_roll_active(
    const sv_dashboard_lvgl_text_roll_t *roll);
void sv_dashboard_lvgl_text_roll_deinit(
    sv_dashboard_lvgl_text_roll_t *roll);
