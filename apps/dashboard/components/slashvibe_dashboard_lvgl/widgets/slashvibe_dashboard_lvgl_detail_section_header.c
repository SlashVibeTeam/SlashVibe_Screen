#include "slashvibe_dashboard_lvgl_detail_section_header.h"

#include <stddef.h>
#include <string.h>

#include "slashvibe_dashboard_lvgl_detail_assets.h"
#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"

static const lv_font_t *font_or_default(const lv_font_t *font)
{
    return font != NULL ? font : LV_FONT_DEFAULT;
}

static lv_obj_t *plain_object(lv_obj_t *parent)
{
    lv_obj_t *object = sv_lvgl_create(
        parent, SV_LVGL_CREATE_OBJECT);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

static lv_obj_t *label(lv_obj_t *parent,
                       const lv_font_t *font,
                       lv_color_t color)
{
    lv_obj_t *object = sv_lvgl_create(
        parent, SV_LVGL_CREATE_LABEL);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_set_style_text_font(object, font_or_default(font), 0);
    lv_obj_set_style_text_color(object, color, 0);
    lv_obj_set_style_text_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_text_letter_space(object, 0, 0);
    lv_label_set_text(object, "");
    return object;
}

static void set_cached_label(lv_obj_t *object,
                             char *cache,
                             size_t capacity,
                             const char *text)
{
    if(object == NULL || cache == NULL || capacity == 0U) return;
    if(text == NULL) text = "";
    if(strcmp(cache, text) == 0) return;
    size_t length = strlen(text);
    if(length >= capacity) length = capacity - 1U;
    memcpy(cache, text, length);
    cache[length] = '\0';
    lv_label_set_text(object, cache);
}

static void copy_cached_text(char *destination,
                             size_t capacity,
                             const char *text)
{
    if(destination == NULL || capacity == 0U) return;
    if(text == NULL) text = "";
    size_t length = strlen(text);
    if(length >= capacity) length = capacity - 1U;
    memcpy(destination, text, length);
    destination[length] = '\0';
}

static void step_meta_transition(
    sv_dashboard_lvgl_detail_section_header_t *header,
    uint32_t now_ms)
{
    if(header == NULL || header->meta == NULL ||
       !header->meta_transition_pending) return;
    const sv_dashboard_lvgl_text_roll_t *roll = &header->title_roll;
    uint8_t count = roll->current_count > roll->incoming_count ?
        roll->current_count : roll->incoming_count;
    uint32_t total = (uint32_t)(count > 0U ? count - 1U : 0U) *
        roll->stagger_ms + roll->duration_ms;
    uint32_t elapsed = now_ms >= roll->started_ms ?
        now_ms - roll->started_ms : 0U;
    uint32_t midpoint = total / 2U;
    if(midpoint == 0U) midpoint = 1U;

    if(elapsed < midpoint) {
        lv_obj_set_style_text_opa(
            header->meta,
            (lv_opa_t)(LV_OPA_COVER -
                ((uint32_t)LV_OPA_COVER * elapsed) / midpoint),
            0);
        return;
    }
    if(!header->meta_transition_swapped) {
        set_cached_label(header->meta,
                         header->meta_text,
                         sizeof(header->meta_text),
                         header->pending_meta_text);
        header->meta_transition_swapped = true;
    }
    if(elapsed < total) {
        uint32_t second_half = total - midpoint;
        lv_obj_set_style_text_opa(
            header->meta,
            second_half == 0U ? LV_OPA_COVER :
                (lv_opa_t)(((uint32_t)LV_OPA_COVER *
                    (elapsed - midpoint)) / second_half),
            0);
        return;
    }
    lv_obj_set_style_text_opa(header->meta, LV_OPA_COVER, 0);
    header->meta_transition_pending = false;
    header->meta_transition_swapped = false;
}

bool sv_dashboard_lvgl_detail_section_header_create(
    sv_dashboard_lvgl_detail_section_header_t *header,
    lv_obj_t *parent,
    int32_t x,
    int32_t y,
    int32_t width,
    const sv_dashboard_lvgl_detail_section_header_config_t *config)
{
    if(header == NULL || parent == NULL || config == NULL || width <= 0) {
        return false;
    }
    memset(header, 0, sizeof(*header));
    header->with_activity = config->with_activity;
    header->reduced_motion = config->reduced_motion;
    header->root = plain_object(parent);
    if(header->root == NULL) return false;
    lv_obj_set_pos(header->root, x, y);
    lv_obj_set_size(header->root, width,
                    SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_H);
    lv_obj_set_flex_flow(header->root, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header->root,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(
        header->root, SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_GAP, 0);

    if(!sv_dashboard_lvgl_text_roll_create(
           &header->title_roll,
           header->root,
           config->title_font,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_TITLE_W,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_H)) return false;
    header->title = header->title_roll.root;

    if(config->with_activity) {
        if(!sv_dashboard_lvgl_activity_dots_create(
               &header->activity,
               header->root,
               config->title_font,
               lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WORKING),
               config->reduced_motion)) {
            return false;
        }
    }

    if(config->with_history_affordance) {
        header->history_affordance = sv_lvgl_create(
            header->root, SV_LVGL_CREATE_IMAGE);
        if(header->history_affordance == NULL) return false;
        lv_obj_remove_style_all(header->history_affordance);
        lv_image_set_src(
            header->history_affordance,
            sv_dashboard_lvgl_detail_history_affordance_asset());
        lv_obj_set_size(header->history_affordance, 14, 19);
        lv_obj_set_style_image_opa(
            header->history_affordance, LV_OPA_50, 0);
    }

    header->meta = label(
        header->root,
        config->meta_font,
        lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT_TERTIARY));
    if(header->meta == NULL) return false;
    lv_label_set_long_mode(header->meta, LV_LABEL_LONG_DOT);
    lv_obj_set_size(header->meta, 1,
                    SV_DASHBOARD_LVGL_DETAIL_SECTION_META_H);
    lv_obj_set_flex_grow(header->meta, 1);
    lv_obj_add_flag(header->root, LV_OBJ_FLAG_HIDDEN);
    return true;
}

void sv_dashboard_lvgl_detail_section_header_render(
    sv_dashboard_lvgl_detail_section_header_t *header,
    const char *title,
    const char *meta,
    lv_color_t title_color,
    const lv_font_t *meta_font,
    uint32_t now_ms,
    bool animate_title)
{
    if(header == NULL || header->root == NULL) return;
    bool title_changed = strcmp(header->title_text, title != NULL ? title : "") != 0;
    if(title_changed) {
        size_t length = strlen(title != NULL ? title : "");
        if(length >= sizeof(header->title_text)) length = sizeof(header->title_text) - 1U;
        memcpy(header->title_text, title != NULL ? title : "", length);
        header->title_text[length] = '\0';
    }
    sv_dashboard_lvgl_text_roll_set(
        &header->title_roll,
        header->title_text,
        title_color,
        now_ms,
        animate_title && !header->reduced_motion);
    if(title_changed && header->with_activity) {
        /* The title retains fixed slots for text rotation and meta alignment; the active dots are placed next to the actual text.
         * Do not follow the right edge of the slot, and do not squeeze the time information at the back. */
        lv_point_t title_size;
        lv_text_get_size(&title_size, header->title_text, header->title_roll.font,
                         0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        int32_t title_width = title_size.x;
        if(title_width > SV_DASHBOARD_LVGL_DETAIL_SECTION_TITLE_W)
            title_width = SV_DASHBOARD_LVGL_DETAIL_SECTION_TITLE_W;
        lv_obj_set_style_translate_x(header->activity.root,
            title_width + SV_DASHBOARD_LVGL_DETAIL_ACTIVITY_TEXT_GAP -
                SV_DASHBOARD_LVGL_DETAIL_SECTION_TITLE_W -
                SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_GAP, 0);
    }
    bool animate_meta = title_changed && animate_title &&
        !header->reduced_motion &&
        sv_dashboard_lvgl_text_roll_active(&header->title_roll);
    if(animate_meta &&
       strcmp(header->meta_text, meta != NULL ? meta : "") != 0) {
        copy_cached_text(header->pending_meta_text,
                         sizeof(header->pending_meta_text),
                         meta);
        header->meta_transition_pending = true;
        header->meta_transition_swapped = false;
        lv_obj_set_style_text_opa(header->meta, LV_OPA_COVER, 0);
    } else if(!header->meta_transition_pending) {
        set_cached_label(header->meta,
                         header->meta_text,
                         sizeof(header->meta_text),
                         meta);
        lv_obj_set_style_text_opa(header->meta, LV_OPA_COVER, 0);
    }
    lv_obj_set_style_text_font(header->meta, font_or_default(meta_font), 0);
}

void sv_dashboard_lvgl_detail_section_header_set_hidden(
    sv_dashboard_lvgl_detail_section_header_t *header,
    bool hidden)
{
    if(header == NULL || header->root == NULL) return;
    if(hidden) lv_obj_add_flag(header->root, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(header->root, LV_OBJ_FLAG_HIDDEN);
}

void sv_dashboard_lvgl_detail_section_header_set_activity(
    sv_dashboard_lvgl_detail_section_header_t *header,
    bool active,
    bool motion_enabled,
    bool restart,
    uint32_t now_ms)
{
    if(header == NULL || !header->with_activity) return;
    sv_dashboard_lvgl_activity_dots_set_active(
        &header->activity, active, motion_enabled, restart, now_ms);
}

void sv_dashboard_lvgl_detail_section_header_tick_activity(
    sv_dashboard_lvgl_detail_section_header_t *header,
    uint32_t now_ms,
    bool periodic_enabled)
{
    if(header == NULL) return;
    sv_dashboard_lvgl_text_roll_step(&header->title_roll, now_ms);
    step_meta_transition(header, now_ms);
    if(!header->with_activity) return;
    sv_dashboard_lvgl_activity_dots_set_active(
        &header->activity,
        header->activity.active,
        periodic_enabled,
        false,
        now_ms);
}

bool sv_dashboard_lvgl_detail_section_header_activity_motion_active(
    const sv_dashboard_lvgl_detail_section_header_t *header)
{
    return header != NULL && header->with_activity &&
           header->activity.active && !header->activity.reduced_motion;
}

uint8_t sv_dashboard_lvgl_detail_section_header_activity_count(
    const sv_dashboard_lvgl_detail_section_header_t *header)
{
    if(header == NULL || !header->with_activity) return 0U;
    return sv_dashboard_lvgl_activity_dots_visible_count(&header->activity);
}

void sv_dashboard_lvgl_detail_section_header_deinit(
    sv_dashboard_lvgl_detail_section_header_t *header)
{
    if(header == NULL) return;
    sv_dashboard_lvgl_text_roll_deinit(&header->title_roll);
    sv_dashboard_lvgl_activity_dots_deinit(&header->activity);
    memset(header, 0, sizeof(*header));
}
