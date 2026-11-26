#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_app_state.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"

typedef struct {
    const lv_font_t *name;
    const lv_font_t *badge;
    const lv_font_t *metric;
    const lv_font_t *token_value;
    const lv_font_t *token_value_medium;
    const lv_font_t *token_value_small;
    const lv_font_t *meta;
    bool reduced_motion;
} sv_dashboard_lvgl_provider_card_config_t;

typedef struct {
    sv_host_provider_t provider;
    sv_app_token_health_t health;
    uint64_t token_id;
    const char *name;
    const char *status;
    const char *value;
    const char *support_primary;
    const char *support_secondary;
} sv_dashboard_lvgl_provider_card_view_t;

typedef enum {
    SV_DASHBOARD_LVGL_NUMERIC_VALUE_PRIMARY = 0,
    SV_DASHBOARD_LVGL_NUMERIC_VALUE_SECONDARY,
} sv_dashboard_lvgl_numeric_value_role_t;

typedef enum {
    SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_NONE = 0,
    SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_PRIMARY,
    SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_SECONDARY,
    SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_HEALTH,
} sv_dashboard_lvgl_provider_feedback_kind_t;

typedef struct {
    lv_obj_t *mask;
    lv_obj_t *outgoing;
    lv_obj_t *incoming;
    int32_t outgoing_x;
    int32_t incoming_x;
    bool outgoing_visible;
    bool incoming_visible;
} sv_dashboard_lvgl_numeric_roll_slot_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *base;
    sv_dashboard_lvgl_numeric_roll_slot_t
        slots[SV_DASHBOARD_MOTION_NUMERIC_CHANGED_SLOTS_MAX];
    const lv_font_t *font;
    uint64_t token_id;
    sv_dashboard_lvgl_numeric_value_role_t value_role;
    lv_color_t color;
    char current_text[24];
    char target_text[24];
    uint32_t started_ms;
    uint32_t generation;
    uint16_t phase_q16;
    uint8_t changed_slot_count;
    bool identity_initialized;
    bool pending;
    bool active;
} sv_dashboard_lvgl_numeric_roll_t;

typedef struct {
    lv_obj_t *container;
    lv_obj_t *image;
    lv_obj_t *name;
    lv_obj_t *status;
    lv_obj_t *value;
    lv_obj_t *support_primary;
    lv_obj_t *support_secondary;
    sv_dashboard_lvgl_numeric_roll_t primary_roll;
    sv_dashboard_lvgl_numeric_roll_t secondary_roll;
    sv_dashboard_motion_track_t health_color_motion;
    sv_dashboard_lvgl_provider_card_config_t config;
    sv_host_provider_t provider;
    sv_app_token_health_t health;
    uint64_t token_id;
    uint32_t health_color_from_rgb;
    uint32_t health_color_to_rgb;
    uint32_t health_color_rgb;
    uint32_t health_color_generation;
    uint16_t health_color_phase_q16;
    uint8_t index;
    bool expanded;
    sv_dashboard_motion_track_t x_motion;
    sv_dashboard_motion_track_t y_motion;
    sv_dashboard_motion_track_t width_motion;
    sv_dashboard_motion_track_t height_motion;
    int32_t presented_x;
    int32_t presented_y;
    int32_t presented_width;
    int32_t presented_height;
    bool presented_geometry_initialized;
    bool health_color_initialized;
    bool health_color_pending;
    bool health_color_active;
    char name_text[40];
    char status_text[17];
    char value_text[17];
    char support_primary_text[24];
    char support_secondary_text[24];
} sv_dashboard_lvgl_provider_card_t;

bool sv_dashboard_lvgl_provider_card_create(
    sv_dashboard_lvgl_provider_card_t *card,
    lv_obj_t *parent,
    uint8_t index,
    const sv_dashboard_lvgl_provider_card_config_t *config);
void sv_dashboard_lvgl_provider_card_render(
    sv_dashboard_lvgl_provider_card_t *card,
    const sv_dashboard_lvgl_provider_card_view_t *view);
void sv_dashboard_lvgl_provider_card_render_at(
    sv_dashboard_lvgl_provider_card_t *card,
    const sv_dashboard_lvgl_provider_card_view_t *view,
    uint32_t now_ms);
void sv_dashboard_lvgl_provider_card_set_expanded(
    sv_dashboard_lvgl_provider_card_t *card,
    bool expanded,
    uint32_t now_ms,
    bool animate);
void sv_dashboard_lvgl_provider_card_step_motion(
    sv_dashboard_lvgl_provider_card_t *card,
    uint32_t now_ms);
void sv_dashboard_lvgl_provider_card_settle_motion(
    sv_dashboard_lvgl_provider_card_t *card);
bool sv_dashboard_lvgl_provider_card_motion_active(
    const sv_dashboard_lvgl_provider_card_t *card);
bool sv_dashboard_lvgl_provider_card_feedback_active(
    const sv_dashboard_lvgl_provider_card_t *card);
bool sv_dashboard_lvgl_provider_card_feedback_pending(
    const sv_dashboard_lvgl_provider_card_t *card);
bool sv_dashboard_lvgl_provider_card_start_feedback(
    sv_dashboard_lvgl_provider_card_t *card,
    sv_dashboard_lvgl_provider_feedback_kind_t kind,
    uint32_t now_ms,
    uint8_t animated_node_budget);
void sv_dashboard_lvgl_provider_card_step_feedback(
    sv_dashboard_lvgl_provider_card_t *card,
    uint32_t now_ms);
void sv_dashboard_lvgl_provider_card_settle_feedback(
    sv_dashboard_lvgl_provider_card_t *card);
uint8_t sv_dashboard_lvgl_provider_card_feedback_animated_nodes(
    const sv_dashboard_lvgl_provider_card_t *card);
const sv_dashboard_lvgl_numeric_roll_t *
sv_dashboard_lvgl_provider_card_active_feedback(
    const sv_dashboard_lvgl_provider_card_t *card);
sv_dashboard_lvgl_provider_feedback_kind_t
sv_dashboard_lvgl_provider_card_active_feedback_kind(
    const sv_dashboard_lvgl_provider_card_t *card);
void sv_dashboard_lvgl_provider_card_move_foreground(
    sv_dashboard_lvgl_provider_card_t *card);
int32_t sv_dashboard_lvgl_provider_card_width(
    const sv_dashboard_lvgl_provider_card_t *card);
int32_t sv_dashboard_lvgl_provider_card_height(
    const sv_dashboard_lvgl_provider_card_t *card);
void sv_dashboard_lvgl_provider_card_deinit(
    sv_dashboard_lvgl_provider_card_t *card);
