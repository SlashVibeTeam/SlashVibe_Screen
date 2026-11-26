#include "slashvibe_dashboard_lvgl_text_roll.h"

#include <stddef.h>
#include <string.h>

#include "sv_lvgl_create.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"

enum {
    TEXT_ROLL_CHAR_DURATION_MS = 170,
    TEXT_ROLL_CHAR_STAGGER_MS = 22,
    TEXT_ROLL_SLOP_START_Q16 = 56000,
    TEXT_ROLL_SLOP_PX = 2,
};

static lv_obj_t *plain_object(lv_obj_t *parent)
{
    lv_obj_t *object = sv_lvgl_create(parent, SV_LVGL_CREATE_OBJECT);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font)
{
    lv_obj_t *object = sv_lvgl_create(parent, SV_LVGL_CREATE_LABEL);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_set_style_text_font(object, font != NULL ? font : LV_FONT_DEFAULT, 0);
    lv_obj_set_style_text_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_text_letter_space(object, 1, 0);
    lv_label_set_long_mode(object, LV_LABEL_LONG_CLIP);
    lv_label_set_text(object, "");
    return object;
}

static bool copy_text(char *destination, size_t capacity, const char *source)
{
    if(destination == NULL || capacity == 0U) return false;
    if(source == NULL) source = "";
    size_t length = strlen(source);
    if(length >= capacity) length = capacity - 1U;
    memcpy(destination, source, length);
    destination[length] = '\0';
    return true;
}

static uint8_t text_length(const char *text)
{
    if(text == NULL) return 0U;
    size_t length = strlen(text);
    return (uint8_t)(length > SV_DASHBOARD_TEXT_ROLL_MAX_CHARS ?
        SV_DASHBOARD_TEXT_ROLL_MAX_CHARS : length);
}

static uint32_t animation_duration_ms(
    const sv_dashboard_lvgl_text_roll_t *roll)
{
    if(roll == NULL) return 0U;
    uint8_t count = roll->current_count > roll->incoming_count ?
        roll->current_count : roll->incoming_count;
    return (uint32_t)(count > 0U ? count - 1U : 0U) *
        roll->stagger_ms + roll->duration_ms;
}

static int32_t text_x(const sv_dashboard_lvgl_text_roll_t *roll,
                      const char *text,
                      uint8_t index)
{
    int32_t x = 0;
    const lv_font_t *font = roll->font != NULL ? roll->font : LV_FONT_DEFAULT;
    uint8_t length = text_length(text);
    for(uint8_t i = 0U; i < index && i < length; ++i) {
        uint32_t next = i + 1U < length ? (uint8_t)text[i + 1U] : 0U;
        x += (int32_t)lv_font_get_glyph_width(font, (uint8_t)text[i], next) + 1;
    }
    return x;
}

static bool ensure_char_layers(sv_dashboard_lvgl_text_roll_t *roll,
                               uint8_t required_count)
{
    if(roll == NULL) return false;
    if(required_count > SV_DASHBOARD_TEXT_ROLL_MAX_CHARS) {
        required_count = SV_DASHBOARD_TEXT_ROLL_MAX_CHARS;
    }
    for(uint8_t i = roll->allocated_char_count; i < required_count; ++i) {
        if(roll->current_chars[i] == NULL) {
            roll->current_chars[i] = label(roll->root, roll->font);
        }
        if(roll->incoming_chars[i] == NULL) {
            roll->incoming_chars[i] = label(roll->root, roll->font);
        }
        if(roll->current_chars[i] == NULL || roll->incoming_chars[i] == NULL) {
            return false;
        }
        lv_obj_set_size(roll->current_chars[i], roll->width, roll->height);
        lv_obj_set_size(roll->incoming_chars[i], roll->width, roll->height);
        lv_obj_add_flag(roll->current_chars[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(roll->incoming_chars[i], LV_OBJ_FLAG_HIDDEN);
        roll->allocated_char_count = (uint8_t)(i + 1U);
    }
    return true;
}

static void hide_char_layers(sv_dashboard_lvgl_text_roll_t *roll)
{
    if(roll == NULL) return;
    for(uint8_t i = 0U; i < roll->allocated_char_count; ++i) {
        if(roll->current_chars[i] != NULL) lv_obj_add_flag(roll->current_chars[i], LV_OBJ_FLAG_HIDDEN);
        if(roll->incoming_chars[i] != NULL) lv_obj_add_flag(roll->incoming_chars[i], LV_OBJ_FLAG_HIDDEN);
    }
}

static uint16_t progress_q16(const sv_dashboard_lvgl_text_roll_t *roll, uint32_t now_ms)
{
    if(roll == NULL || !roll->active) return UINT16_MAX;
    uint32_t elapsed = now_ms >= roll->started_ms ? now_ms - roll->started_ms : 0U;
    uint32_t total = animation_duration_ms(roll);
    if(elapsed >= total) return UINT16_MAX;
    return (uint16_t)(((uint64_t)elapsed * UINT16_MAX) / total);
}

static void commit_incoming(sv_dashboard_lvgl_text_roll_t *roll)
{
    copy_text(roll->current_text, sizeof(roll->current_text), roll->incoming_text);
    roll->current_color = roll->incoming_color;
    lv_label_set_text(roll->current, roll->current_text);
    lv_obj_set_style_text_color(roll->current, roll->current_color, 0);
    lv_obj_set_pos(roll->current, 0, 0);
    lv_obj_set_style_text_opa(roll->current, LV_OPA_COVER, 0);
    lv_obj_clear_flag(roll->current, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(roll->incoming, LV_OBJ_FLAG_HIDDEN);
    hide_char_layers(roll);
    roll->active = false;
}

static void commit_current(sv_dashboard_lvgl_text_roll_t *roll)
{
    lv_obj_set_pos(roll->current, 0, 0);
    lv_obj_set_style_text_opa(roll->current, LV_OPA_COVER, 0);
    lv_obj_clear_flag(roll->current, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(roll->incoming, LV_OBJ_FLAG_HIDDEN);
    hide_char_layers(roll);
    roll->active = false;
}

static void settle(sv_dashboard_lvgl_text_roll_t *roll, uint32_t now_ms)
{
    if(roll == NULL || !roll->active) return;
    if(progress_q16(roll, now_ms) >= 32768U) commit_incoming(roll);
    else commit_current(roll);
}

bool sv_dashboard_lvgl_text_roll_create(sv_dashboard_lvgl_text_roll_t *roll,
    lv_obj_t *parent, const lv_font_t *font, int32_t width, int32_t height)
{
    if(roll == NULL || parent == NULL || width <= 0 || height <= 0) return false;
    memset(roll, 0, sizeof(*roll));
    roll->width = width;
    roll->height = height;
    roll->font = font != NULL ? font : LV_FONT_DEFAULT;
    roll->duration_ms = TEXT_ROLL_CHAR_DURATION_MS;
    roll->stagger_ms = TEXT_ROLL_CHAR_STAGGER_MS;
    roll->root = plain_object(parent);
    if(roll->root == NULL) return false;
    lv_obj_set_size(roll->root, width, height);
    roll->current = label(roll->root, roll->font);
    roll->incoming = label(roll->root, roll->font);
    if(roll->current == NULL || roll->incoming == NULL) goto fail;
    lv_obj_set_size(roll->current, width, height);
    lv_obj_set_size(roll->incoming, width, height);
    lv_obj_add_flag(roll->incoming, LV_OBJ_FLAG_HIDDEN);
    return true;
fail:
    if(roll->root != NULL) lv_obj_delete(roll->root);
    memset(roll, 0, sizeof(*roll));
    return false;
}

void sv_dashboard_lvgl_text_roll_set(sv_dashboard_lvgl_text_roll_t *roll,
    const char *text, lv_color_t color, uint32_t now_ms, bool animate)
{
    if(roll == NULL || roll->root == NULL) return;
    if(text == NULL) text = "";
    if(!animate) {
        copy_text(roll->incoming_text, sizeof(roll->incoming_text), text);
        roll->incoming_color = color;
        roll->initialized = true;
        commit_incoming(roll);
        return;
    }
    if(roll->active && strcmp(roll->incoming_text, text) == 0 && lv_color_eq(roll->incoming_color, color)) return;
    if(roll->initialized && !roll->active && strcmp(roll->current_text, text) == 0 && lv_color_eq(roll->current_color, color)) return;
    if(!roll->initialized) {
        copy_text(roll->current_text, sizeof(roll->current_text), text);
        roll->current_color = color;
        lv_label_set_text(roll->current, roll->current_text);
        lv_obj_set_style_text_color(roll->current, color, 0);
        roll->initialized = true;
        return;
    }
    if(roll->active) settle(roll, now_ms);
    const uint8_t current_count = text_length(roll->current_text);
    const uint8_t incoming_count = text_length(text);
    const uint8_t required_count = current_count > incoming_count ?
        current_count : incoming_count;
    if(!ensure_char_layers(roll, required_count)) {
        copy_text(roll->current_text, sizeof(roll->current_text), text);
        roll->current_color = color;
        lv_label_set_text(roll->current, roll->current_text);
        lv_obj_set_style_text_color(roll->current, color, 0);
        lv_obj_clear_flag(roll->current, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(roll->incoming, LV_OBJ_FLAG_HIDDEN);
        hide_char_layers(roll);
        return;
    }
    copy_text(roll->incoming_text, sizeof(roll->incoming_text), text);
    roll->incoming_color = color;
    roll->current_count = current_count;
    roll->incoming_count = incoming_count;
    for(uint8_t i = 0U; i < roll->allocated_char_count; ++i) {
        bool old_visible = i < roll->current_count;
        bool new_visible = i < roll->incoming_count;
        char old_char[2] = {old_visible ? roll->current_text[i] : '\0', '\0'};
        char new_char[2] = {new_visible ? roll->incoming_text[i] : '\0', '\0'};
        lv_label_set_text(roll->current_chars[i], old_char);
        lv_label_set_text(roll->incoming_chars[i], new_char);
        lv_obj_set_style_text_color(roll->current_chars[i], roll->current_color, 0);
        lv_obj_set_style_text_color(roll->incoming_chars[i], color, 0);
        lv_obj_set_x(roll->current_chars[i], text_x(roll, roll->current_text, i));
        lv_obj_set_x(roll->incoming_chars[i], text_x(roll, roll->incoming_text, i));
        lv_obj_set_y(roll->current_chars[i], 0);
        lv_obj_set_y(roll->incoming_chars[i], -roll->height);
        lv_obj_set_style_text_opa(roll->current_chars[i], LV_OPA_COVER, 0);
        lv_obj_set_style_text_opa(roll->incoming_chars[i], LV_OPA_TRANSP, 0);
        if(old_visible) lv_obj_clear_flag(roll->current_chars[i], LV_OBJ_FLAG_HIDDEN);
        if(new_visible) lv_obj_clear_flag(roll->incoming_chars[i], LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_add_flag(roll->current, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(roll->incoming, LV_OBJ_FLAG_HIDDEN);
    roll->started_ms = now_ms;
    roll->active = true;
}

static int32_t slop_offset(uint16_t progress)
{
    if(progress <= TEXT_ROLL_SLOP_START_Q16) return 0;
    uint32_t tail = (uint32_t)(progress - TEXT_ROLL_SLOP_START_Q16) * UINT16_MAX /
        (UINT16_MAX - TEXT_ROLL_SLOP_START_Q16);
    uint32_t bump = tail <= 32768U ? tail * 2U : (UINT16_MAX - tail) * 2U;
    return (int32_t)((bump * TEXT_ROLL_SLOP_PX) / UINT16_MAX);
}

void sv_dashboard_lvgl_text_roll_step(sv_dashboard_lvgl_text_roll_t *roll, uint32_t now_ms)
{
    if(roll == NULL || !roll->active) return;
    bool any_active = false;
    const uint8_t active_count = roll->current_count > roll->incoming_count ?
        roll->current_count : roll->incoming_count;
    for(uint8_t i = 0U; i < active_count; ++i) {
        bool old_visible = i < roll->current_count;
        bool new_visible = i < roll->incoming_count;
        if(!old_visible && !new_visible) continue;
        uint32_t start = roll->started_ms + (uint32_t)i * roll->stagger_ms;
        uint32_t elapsed = now_ms >= start ? now_ms - start : 0U;
        uint16_t linear = elapsed >= roll->duration_ms ? UINT16_MAX :
            (uint16_t)(((uint64_t)elapsed * UINT16_MAX) / roll->duration_ms);
        uint16_t eased = sv_dashboard_motion_ease_q16(
            SV_DASHBOARD_MOTION_EASE_OUT, linear);
        int32_t slop = slop_offset(linear);
        if(linear < UINT16_MAX) any_active = true;
        if(old_visible) {
            lv_obj_set_y(roll->current_chars[i], sv_dashboard_motion_lerp(0, roll->height, eased) + slop);
            lv_obj_set_style_text_opa(roll->current_chars[i], (lv_opa_t)(LV_OPA_COVER - ((uint32_t)LV_OPA_COVER * eased / UINT16_MAX)), 0);
        }
        if(new_visible) {
            lv_obj_set_y(roll->incoming_chars[i], sv_dashboard_motion_lerp(-roll->height, 0, eased) - slop);
            lv_obj_set_style_text_opa(roll->incoming_chars[i], (lv_opa_t)(((uint32_t)LV_OPA_COVER * eased) / UINT16_MAX), 0);
        }
    }
    if(!any_active) commit_incoming(roll);
}

bool sv_dashboard_lvgl_text_roll_active(const sv_dashboard_lvgl_text_roll_t *roll)
{
    return roll != NULL && roll->active;
}

void sv_dashboard_lvgl_text_roll_stop(sv_dashboard_lvgl_text_roll_t *roll, uint32_t now_ms)
{
    (void)now_ms;
    if(roll != NULL && roll->active) commit_incoming(roll);
}

void sv_dashboard_lvgl_text_roll_deinit(sv_dashboard_lvgl_text_roll_t *roll)
{
    if(roll == NULL) return;
    if(roll->root != NULL) lv_obj_delete(roll->root);
    memset(roll, 0, sizeof(*roll));
}
