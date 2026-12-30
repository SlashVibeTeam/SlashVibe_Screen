#include "slashvibe_dashboard_lvgl_detail_components.h"

#include <stddef.h>
#include <string.h>

#include "slashvibe_dashboard_lvgl_detail_assets.h"
#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"
#include "slashvibe_dashboard_lvgl_reading_marker.h"

enum {
    STEP_MARKER_W = 22,
    STEP_MARKER_H = 23,
    STEP_LABEL_X = 36,
    TIMELINE_MARKER_SIZE = 6,
    TIMELINE_LINE_X = 15,
    TIMELINE_LINE_W = 2,
    TIMELINE_CENTER_X = TIMELINE_LINE_X + TIMELINE_LINE_W / 2,
    TIMELINE_MARKER_X = TIMELINE_CENTER_X - TIMELINE_MARKER_SIZE / 2,
    TIMELINE_AGE_X = 31,
    TIMELINE_AGE_W = 72,
    TIMELINE_LABEL_X = 116,
    TIMELINE_LABEL_LINE_SPACE = 8,
    TIMELINE_SECTION_BOTTOM_PAD = 16,
    SCROLLBAR_THUMB_MIN_H = 56,
    VOICE_LIGHT_HALO_SIZE = 164,
    VOICE_LIGHT_RING_SIZE = 126,
    VOICE_LIGHT_CORE_SIZE = 72,
    VOICE_LIGHT_CENTER_X = SV_DASHBOARD_LVGL_DETAIL_INNER_W / 2,
};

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
    lv_obj_set_style_text_font(object, font != NULL ? font : LV_FONT_DEFAULT, 0);
    lv_obj_set_style_text_color(object, color, 0);
    lv_obj_set_style_text_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_text_letter_space(object, 0, 0);
    return object;
}

static bool set_cached_label(lv_obj_t *object,
                             char *cache,
                             size_t capacity,
                             const char *text)
{
    if(object == NULL || cache == NULL || capacity == 0U) return false;
    if(text == NULL) text = "";
    if(strcmp(cache, text) == 0) return false;
    size_t length = strlen(text);
    if(length >= capacity) length = capacity - 1U;
    memcpy(cache, text, length);
    cache[length] = '\0';
    lv_label_set_text(object, cache);
    return true;
}

bool sv_dashboard_lvgl_step_list_create(
    sv_dashboard_lvgl_step_list_t *steps,
    lv_obj_t *parent,
    const lv_font_t *font,
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t row_step,
    uint8_t capacity)
{
    if(steps == NULL || parent == NULL || width <= STEP_LABEL_X ||
       row_step < STEP_MARKER_H || capacity == 0U) {
        return false;
    }
    if(capacity > SLASHVIBE_WORKING_MESSAGE_COUNT_MAX) {
        capacity = SLASHVIBE_WORKING_MESSAGE_COUNT_MAX;
    }
    memset(steps, 0, sizeof(*steps));
    memset(steps->marker_kind, UINT8_MAX, sizeof(steps->marker_kind));
    steps->width = width;
    steps->row_step = row_step;
    steps->capacity = capacity;
    steps->root = plain_object(parent);
    if(steps->root == NULL) return false;
    lv_obj_set_pos(steps->root, x, y);
    lv_obj_set_size(steps->root, width, row_step * capacity);

    for(uint8_t index = 0U; index < capacity; ++index) {
        steps->marker[index] = sv_lvgl_create(
            steps->root, SV_LVGL_CREATE_IMAGE);
        if(steps->marker[index] == NULL) return false;
        lv_obj_remove_style_all(steps->marker[index]);
        lv_obj_set_pos(steps->marker[index], 0, index * row_step);
        lv_obj_set_size(steps->marker[index], STEP_MARKER_W, STEP_MARKER_H);

        steps->label[index] = label(
            steps->root,
            font,
            lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT));
        if(steps->label[index] == NULL) return false;
        lv_label_set_long_mode(steps->label[index], LV_LABEL_LONG_DOT);
        lv_obj_set_pos(steps->label[index],
                       STEP_LABEL_X,
                       index * row_step - 1);
        lv_obj_set_size(steps->label[index],
                        width - STEP_LABEL_X,
                        row_step - 2);
        lv_obj_add_flag(steps->marker[index], LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(steps->label[index], LV_OBJ_FLAG_HIDDEN);
    }
    return true;
}

int32_t sv_dashboard_lvgl_step_list_render(
    sv_dashboard_lvgl_step_list_t *steps,
    const slashvibe_working_history_t *history,
    uint8_t maximum_rows)
{
    if(steps == NULL || steps->root == NULL) return 0;
    uint8_t count = history != NULL ? history->count : 0U;
    if(count > steps->capacity) count = steps->capacity;
    if(count > maximum_rows) count = maximum_rows;

    for(uint8_t index = 0U; index < steps->capacity; ++index) {
        bool visible = index < count;
        if(!visible) {
            lv_obj_add_flag(steps->marker[index], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(steps->label[index], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        sv_dashboard_lvgl_detail_step_kind_t kind =
            index == 0U ? SV_DASHBOARD_LVGL_DETAIL_STEP_FIRST :
            index + 1U == count ? SV_DASHBOARD_LVGL_DETAIL_STEP_ACTIVE :
                                  SV_DASHBOARD_LVGL_DETAIL_STEP_REPEAT;
        if(steps->marker_kind[index] != (uint8_t)kind) {
            lv_image_set_src(steps->marker[index],
                             sv_dashboard_lvgl_detail_step_asset(kind));
            steps->marker_kind[index] = (uint8_t)kind;
        }
        set_cached_label(steps->label[index],
                         steps->label_text[index],
                         sizeof(steps->label_text[index]),
                         history->messages[index]);
        lv_obj_clear_flag(steps->marker[index], LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(steps->label[index], LV_OBJ_FLAG_HIDDEN);
    }
    int32_t height = count > 0U ?
        (count - 1) * steps->row_step + STEP_MARKER_H : 0;
    lv_obj_set_height(steps->root, height > 0 ? height : 1);
    return height;
}

int32_t sv_dashboard_lvgl_step_list_render_working_items(
    sv_dashboard_lvgl_step_list_t *steps,
    const slashvibe_working_items_t *items,
    uint8_t maximum_rows)
{
    if(steps == NULL || steps->root == NULL) return 0;
    uint8_t count = items != NULL ? items->count : 0U;
    if(count > steps->capacity) count = steps->capacity;
    if(count > maximum_rows) count = maximum_rows;

    for(uint8_t index = 0U; index < steps->capacity; ++index) {
        bool visible = index < count;
        if(!visible) {
            lv_obj_add_flag(steps->marker[index], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(steps->label[index], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        const slashvibe_working_item_t *item = &items->items[index];
        sv_dashboard_lvgl_detail_step_kind_t kind;
        if(item->state == SLASHVIBE_WORKING_ITEM_ACTIVE ||
           item->state == SLASHVIBE_WORKING_ITEM_FAILED) {
            kind = SV_DASHBOARD_LVGL_DETAIL_STEP_ACTIVE;
        } else if(index == 0U) {
            kind = SV_DASHBOARD_LVGL_DETAIL_STEP_FIRST;
        } else {
            kind = SV_DASHBOARD_LVGL_DETAIL_STEP_REPEAT;
        }
        if(steps->marker_kind[index] != (uint8_t)kind) {
            lv_image_set_src(steps->marker[index],
                             sv_dashboard_lvgl_detail_step_asset(kind));
            steps->marker_kind[index] = (uint8_t)kind;
        }
        set_cached_label(steps->label[index],
                         steps->label_text[index],
                         sizeof(steps->label_text[index]),
                         item->text);
        lv_obj_clear_flag(steps->marker[index], LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(steps->label[index], LV_OBJ_FLAG_HIDDEN);
    }
    int32_t height = count > 0U ?
        (count - 1) * steps->row_step + STEP_MARKER_H : 0;
    lv_obj_set_height(steps->root, height > 0 ? height : 1);
    return height;
}

void sv_dashboard_lvgl_step_list_set_hidden(
    sv_dashboard_lvgl_step_list_t *steps,
    bool hidden)
{
    if(steps == NULL || steps->root == NULL) return;
    if(hidden) lv_obj_add_flag(steps->root, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(steps->root, LV_OBJ_FLAG_HIDDEN);
}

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
    bool wrap)
{
    if(timeline == NULL || parent == NULL || width <= TIMELINE_LABEL_X ||
       row_height < 24 || capacity == 0U) {
        return false;
    }
    if(capacity > SLASHVIBE_WORKING_MESSAGE_COUNT_MAX) {
        capacity = SLASHVIBE_WORKING_MESSAGE_COUNT_MAX;
    }
    memset(timeline, 0, sizeof(*timeline));
    timeline->width = width;
    timeline->row_height = row_height;
    timeline->capacity = capacity;
    timeline->active_index = -1;
    timeline->wrap = wrap;
    timeline->root = plain_object(parent);
    if(timeline->root == NULL) return false;
    lv_obj_add_flag(timeline->root, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_pos(timeline->root, x, y);
    lv_obj_set_size(timeline->root, width, row_height * capacity);

    static const uint32_t line_colors[3] = {0x414141, 0x56616A, 0x4EAFFF};
    for(uint8_t index = 0U; index < 3U; ++index) {
        timeline->line[index] = plain_object(timeline->root);
        if(timeline->line[index] == NULL) return false;
        int32_t segment_h = (row_height * capacity) / 3;
        lv_obj_set_pos(timeline->line[index],
                       TIMELINE_LINE_X,
                       index * segment_h);
        lv_obj_set_size(timeline->line[index], TIMELINE_LINE_W,
                        index == 2U ? row_height * capacity - index * segment_h :
                                      segment_h);
        lv_obj_set_style_bg_color(timeline->line[index],
                                  lv_color_hex(line_colors[index]), 0);
        lv_obj_set_style_bg_opa(timeline->line[index], LV_OPA_COVER, 0);
    }

    for(uint8_t index = 0U; index < 2U; ++index) {
        if(!sv_dashboard_lvgl_status_glow_create_centered(
               &timeline->halo[index], timeline->root,
               TIMELINE_CENTER_X, 0)) return false;
        lv_obj_add_flag(timeline->halo[index].root, LV_OBJ_FLAG_HIDDEN);
    }

    for(uint8_t index = 0U; index < capacity; ++index) {
        timeline->marker[index] = plain_object(timeline->root);
        if(timeline->marker[index] == NULL) return false;
        lv_obj_set_pos(timeline->marker[index],
                       TIMELINE_MARKER_X,
                       index * row_height);
        lv_obj_set_size(timeline->marker[index],
                        TIMELINE_MARKER_SIZE,
                        TIMELINE_MARKER_SIZE);
        lv_obj_set_style_radius(timeline->marker[index], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(timeline->marker[index],
                                  lv_color_hex(0x6590B4), 0);
        lv_obj_set_style_bg_opa(timeline->marker[index], LV_OPA_COVER, 0);

        timeline->age[index] = label(
            timeline->root,
            meta_font,
            lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY));
        if(timeline->age[index] == NULL) return false;
        lv_label_set_long_mode(timeline->age[index], LV_LABEL_LONG_DOT);
        lv_obj_set_pos(timeline->age[index],
                       TIMELINE_AGE_X,
                       index * row_height);
        lv_obj_set_size(timeline->age[index], TIMELINE_AGE_W, row_height - 4);

        timeline->label[index] = label(
            timeline->root,
            font,
            lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT));
        if(timeline->label[index] == NULL) return false;
        lv_label_set_long_mode(timeline->label[index], LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_line_space(timeline->label[index],
                                         TIMELINE_LABEL_LINE_SPACE, 0);
        lv_obj_set_pos(timeline->label[index],
                       TIMELINE_LABEL_X,
                       index * row_height);
        lv_obj_set_size(timeline->label[index],
                        width - TIMELINE_LABEL_X,
                        row_height - 4);
        lv_obj_add_flag(timeline->marker[index], LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(timeline->age[index], LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(timeline->label[index], LV_OBJ_FLAG_HIDDEN);
    }
    return true;
}

static int32_t timeline_text_height(const sv_dashboard_lvgl_timeline_t *timeline,
                                    uint8_t index)
{
    const lv_font_t *font = lv_obj_get_style_text_font(timeline->label[index], 0);
    lv_point_t text_size = {0};
    lv_text_get_size(&text_size,
                     timeline->label_text[index],
                     font != NULL ? font : LV_FONT_DEFAULT,
                     0,
                     TIMELINE_LABEL_LINE_SPACE,
                     timeline->width - TIMELINE_LABEL_X,
                     LV_TEXT_FLAG_NONE);
    int32_t minimum = lv_font_get_line_height(
        font != NULL ? font : LV_FONT_DEFAULT);
    int32_t maximum = minimum;
    if(timeline->wrap && index + 1U == timeline->count) {
        maximum = minimum * 2 + TIMELINE_LABEL_LINE_SPACE;
    }
    if(text_size.y < minimum) return minimum;
    return text_size.y > maximum ? maximum : text_size.y;
}

static void layout_timeline_sections(sv_dashboard_lvgl_timeline_t *timeline)
{
    int32_t top = 0;
    int32_t content_origin = lv_obj_get_y(timeline->root);
    for(uint8_t index = 0U; index < timeline->count; ++index) {
        int32_t text_height = timeline_text_height(timeline, index);
        const lv_font_t *body_font = lv_obj_get_style_text_font(
            timeline->label[index], 0);
        const lv_font_t *age_font = lv_obj_get_style_text_font(
            timeline->age[index], 0);
        int32_t body_line_height = lv_font_get_line_height(
            body_font != NULL ? body_font : LV_FONT_DEFAULT);
        int32_t age_line_height = lv_font_get_line_height(
            age_font != NULL ? age_font : LV_FONT_DEFAULT);
        int32_t age_y = top + body_line_height - age_line_height;
        if(age_y < top) age_y = top;
        int32_t section_height = text_height + TIMELINE_SECTION_BOTTOM_PAD;
        if(section_height < timeline->row_height) {
            section_height = timeline->row_height;
        }
        timeline->section_top[index] = content_origin + top;
        timeline->section_height[index] = section_height;
        lv_obj_set_y(timeline->label[index], top);
        lv_obj_set_height(timeline->label[index], text_height);
        lv_obj_set_y(timeline->age[index], age_y);
        lv_obj_set_height(timeline->age[index], age_line_height);
        int32_t marker_center_y = age_y + age_line_height / 2;
        lv_obj_set_y(timeline->marker[index],
                     marker_center_y - TIMELINE_MARKER_SIZE / 2);
        top += section_height;
    }
    timeline->content_height = top;
}

static const char *timeline_age_label(uint8_t index, uint8_t count)
{
    static const char *labels[] = {"PAST", "THEN", "NEXT", "LATE", "NOW"};
    uint8_t label_count = (uint8_t)(sizeof(labels) / sizeof(labels[0]));
    uint8_t offset = count < label_count ? label_count - count : 0U;
    uint8_t label_index = offset + index;
    if(label_index >= label_count) label_index = label_count - 1U;
    return labels[label_index];
}

static lv_color_t timeline_stage_color(uint8_t index,
                                       uint8_t count,
                                       lv_color_t accent)
{
    if(count <= 1U || index + 1U == count) return accent;
    if(index + 2U >= count ||
       (uint16_t)(index + 1U) * 2U >= count) {
        return lv_color_mix(accent, lv_color_hex(0x56616A), LV_OPA_50);
    }
    return lv_color_mix(accent, lv_color_hex(0x5A5A5A), LV_OPA_20);
}

static void layout_timeline_line(sv_dashboard_lvgl_timeline_t *timeline,
                                 lv_color_t accent)
{
    for(uint8_t segment = 0U; segment < 3U; ++segment) {
        lv_obj_add_flag(timeline->line[segment], LV_OBJ_FLAG_HIDDEN);
    }
    if(timeline->count < 2U) return;

    uint8_t latest = timeline->count - 1U;
    int32_t start_y = lv_obj_get_y(timeline->label[0]);
    int32_t latest_label_y = lv_obj_get_y(timeline->label[latest]);
    int32_t latest_label_height = lv_obj_get_height(timeline->label[latest]);
    const lv_font_t *latest_font = lv_obj_get_style_text_font(
        timeline->label[latest], 0);
    int32_t line_height = lv_font_get_line_height(
        latest_font != NULL ? latest_font : LV_FONT_DEFAULT);
    int32_t end_y = latest_label_height > line_height ?
        latest_label_y + latest_label_height :
        lv_obj_get_y(timeline->marker[latest]) + TIMELINE_MARKER_SIZE / 2;
    if(end_y <= start_y) return;

    lv_obj_set_y(timeline->line[0], start_y);
    lv_obj_set_height(timeline->line[0], end_y - start_y);
    lv_obj_set_style_bg_color(
        timeline->line[0],
        lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN), 0);
    lv_obj_set_style_bg_grad_color(timeline->line[0], accent, 0);
    lv_obj_set_style_bg_grad_dir(timeline->line[0], LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_stop(timeline->line[0], 0, 0);
    lv_obj_set_style_bg_grad_stop(timeline->line[0], 255, 0);
    lv_obj_clear_flag(timeline->line[0], LV_OBJ_FLAG_HIDDEN);
}

static void layout_timeline_halos(sv_dashboard_lvgl_timeline_t *timeline,
                                  lv_color_t accent)
{
    for(uint8_t index = 0U; index < 2U; ++index) {
        lv_obj_add_flag(timeline->halo[index].root, LV_OBJ_FLAG_HIDDEN);
    }
    if(timeline->count == 0U) return;

    uint8_t first = timeline->count > 1U ? timeline->count - 2U :
                                           timeline->count - 1U;
    uint8_t halo_count = timeline->count > 1U ? 2U : 1U;
    for(uint8_t offset = 0U; offset < halo_count; ++offset) {
        uint8_t halo_index = halo_count == 1U ? 1U : offset;
        uint8_t row = first + offset;
        int32_t center_y = lv_obj_get_y(timeline->marker[row]) +
                           TIMELINE_MARKER_SIZE / 2;
        lv_color_t color = timeline_stage_color(row, timeline->count, accent);
        sv_dashboard_lvgl_status_glow_set_center(
            &timeline->halo[halo_index], TIMELINE_CENTER_X, center_y);
        sv_dashboard_lvgl_status_glow_set_color(
            &timeline->halo[halo_index], color);
        lv_obj_set_style_image_recolor(
            timeline->halo[halo_index].core, lv_color_white(), 0);
        lv_obj_set_style_image_recolor_opa(
            timeline->halo[halo_index].core, LV_OPA_COVER, 0);
        if(halo_index == 0U) {
            sv_dashboard_lvgl_status_glow_set_scale(
                &timeline->halo[halo_index], 256U, 320U);
            lv_obj_set_style_image_opa(
                timeline->halo[halo_index].halo, LV_OPA_40, 0);
            lv_obj_set_style_image_opa(
                timeline->halo[halo_index].core, LV_OPA_COVER, 0);
        } else {
            sv_dashboard_lvgl_status_glow_set_scale(
                &timeline->halo[halo_index],
                SV_DASHBOARD_LVGL_MARKER_HALO_SCALE,
                SV_DASHBOARD_LVGL_MARKER_CORE_SCALE);
            lv_obj_set_style_image_opa(
                timeline->halo[halo_index].halo,
                SV_DASHBOARD_LVGL_STATUS_BREATH_REST_OPA, 0);
            lv_obj_set_style_image_opa(
                timeline->halo[halo_index].core, LV_OPA_COVER, 0);
        }
        lv_obj_clear_flag(timeline->halo[halo_index].root,
                          LV_OBJ_FLAG_HIDDEN);
    }
}

int32_t sv_dashboard_lvgl_timeline_render(
    sv_dashboard_lvgl_timeline_t *timeline,
    const slashvibe_working_history_t *history,
    uint8_t maximum_rows,
    bool preserve_reading_context,
    int32_t *out_rebase_delta)
{
    if(out_rebase_delta != NULL) *out_rebase_delta = 0;
    if(timeline == NULL || timeline->root == NULL) return 0;
    uint8_t total_count = history != NULL ? history->count : 0U;
    if(total_count > SLASHVIBE_WORKING_MESSAGE_COUNT_MAX) {
        total_count = SLASHVIBE_WORKING_MESSAGE_COUNT_MAX;
    }
    uint8_t count = total_count;
    if(count > timeline->capacity) count = timeline->capacity;
    if(count > maximum_rows) count = maximum_rows;
    lv_color_t accent = timeline->active_color_initialized ?
        timeline->active_color :
        lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WORKING);
    uint8_t source_offset = total_count - count;
    bool previous_active_valid = preserve_reading_context &&
        timeline->active_index >= 0 &&
        (uint8_t)timeline->active_index < timeline->count;
    uint8_t previous_active = previous_active_valid ?
        (uint8_t)timeline->active_index : 0U;
    uint32_t previous_key = previous_active_valid ?
        timeline->section_key[previous_active] : 0U;
    int32_t previous_top = previous_active_valid ?
        timeline->section_top[previous_active] : 0;
    bool layout_changed = count != timeline->count;
    for(uint8_t index = 0U; index < timeline->capacity; ++index) {
        bool visible = index < count;
        if(!visible) {
            lv_obj_set_style_bg_color(timeline->marker[index],
                                      lv_color_hex(0x6590B4), 0);
            lv_obj_add_flag(timeline->marker[index], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(timeline->age[index], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(timeline->label[index], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        uint8_t source_index = source_offset + index;
        lv_color_t stage_color = timeline_stage_color(index, count, accent);
        lv_obj_set_style_bg_color(timeline->marker[index], stage_color, 0);
        lv_obj_set_style_text_color(timeline->age[index], stage_color, 0);
        set_cached_label(timeline->age[index],
                         timeline->age_text[index],
                         sizeof(timeline->age_text[index]),
                         timeline_age_label(index, count));
        if(set_cached_label(timeline->label[index],
                            timeline->label_text[index],
                            sizeof(timeline->label_text[index]),
                            history->messages[source_index])) {
            layout_changed = true;
        }
        timeline->section_key[index] =
            sv_dashboard_lvgl_reading_marker_key(
                history->messages[source_index]);
        if(index + 2U >= count) {
            lv_obj_add_flag(timeline->marker[index], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_clear_flag(timeline->marker[index], LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_clear_flag(timeline->age[index], LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(timeline->label[index], LV_OBJ_FLAG_HIDDEN);
    }
    timeline->count = count;
    if(layout_changed) {
        layout_timeline_sections(timeline);
        timeline->active_color_initialized = false;
        if(previous_active_valid && out_rebase_delta != NULL) {
            *out_rebase_delta =
                sv_dashboard_lvgl_reading_marker_rebase_delta(
                    previous_key,
                    previous_top,
                    previous_active,
                    timeline->section_key,
                    timeline->section_top,
                    timeline->count);
        }
    }
    int32_t height = timeline->content_height;
    lv_obj_set_height(timeline->root, height > 0 ? height : 1);
    layout_timeline_line(timeline, accent);
    layout_timeline_halos(timeline, accent);
    if(timeline->active_index >= (int8_t)timeline->count) {
        timeline->active_index = -1;
    }
    return height;
}

void sv_dashboard_lvgl_timeline_set_active(
    sv_dashboard_lvgl_timeline_t *timeline,
    int8_t active_index,
    lv_color_t active_color,
    bool animate)
{
    if(timeline == NULL || timeline->root == NULL) return;
    if(active_index < 0 || (uint8_t)active_index >= timeline->count) {
        active_index = -1;
    }
    if(active_index == timeline->active_index &&
       timeline->active_color_initialized &&
       lv_color_eq(active_color, timeline->active_color)) {
        return;
    }
    timeline->active_index = active_index;
    timeline->active_color = active_color;
    timeline->active_color_initialized = true;
    for(uint8_t index = 0U; index < timeline->capacity; ++index) {
        lv_color_t stage_color = timeline_stage_color(
            index, timeline->count, active_color);
        lv_obj_set_style_bg_color(timeline->marker[index],
                                  stage_color, 0);
        lv_obj_set_style_text_color(timeline->age[index], stage_color, 0);
    }
    (void)animate;
    layout_timeline_line(timeline, active_color);
    layout_timeline_halos(timeline, active_color);
}

void sv_dashboard_lvgl_timeline_set_hidden(
    sv_dashboard_lvgl_timeline_t *timeline,
    bool hidden)
{
    if(timeline == NULL || timeline->root == NULL) return;
    if(hidden) lv_obj_add_flag(timeline->root, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(timeline->root, LV_OBJ_FLAG_HIDDEN);
}

void sv_dashboard_lvgl_timeline_set_y(
    sv_dashboard_lvgl_timeline_t *timeline,
    int32_t y)
{
    if(timeline == NULL || timeline->root == NULL) return;
    int32_t delta = y - lv_obj_get_y(timeline->root);
    if(delta == 0) return;
    lv_obj_set_y(timeline->root, y);
    for(uint8_t index = 0U; index < timeline->count; ++index) {
        timeline->section_top[index] += delta;
    }
}

bool sv_dashboard_lvgl_scrollbar_create(
    sv_dashboard_lvgl_scrollbar_t *scrollbar,
    lv_obj_t *parent,
    int32_t x,
    int32_t y,
    int32_t height)
{
    if(scrollbar == NULL || parent == NULL || height <= 0) return false;
    memset(scrollbar, 0, sizeof(*scrollbar));
    scrollbar->track_height = height;
    scrollbar->root = plain_object(parent);
    if(scrollbar->root == NULL) return false;
    lv_obj_set_pos(scrollbar->root, x, y);
    lv_obj_set_size(scrollbar->root, 12, height);
    scrollbar->track = plain_object(scrollbar->root);
    if(scrollbar->track == NULL) return false;
    lv_obj_set_pos(scrollbar->track, 5, 0);
    lv_obj_set_size(scrollbar->track, 2, height);
    lv_obj_set_style_radius(scrollbar->track, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(scrollbar->track, lv_color_hex(0x414141), 0);
    lv_obj_set_style_bg_opa(scrollbar->track, LV_OPA_COVER, 0);
    scrollbar->thumb = plain_object(scrollbar->root);
    if(scrollbar->thumb == NULL) return false;
    lv_obj_set_pos(scrollbar->thumb, 3, 0);
    lv_obj_set_size(scrollbar->thumb, 6, height);
    lv_obj_set_style_radius(scrollbar->thumb, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(scrollbar->thumb,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WORKING), 0);
    lv_obj_set_style_bg_opa(scrollbar->thumb, LV_OPA_COVER, 0);
    return true;
}

void sv_dashboard_lvgl_scrollbar_set(
    sv_dashboard_lvgl_scrollbar_t *scrollbar,
    int32_t scroll_y,
    int32_t content_height,
    int32_t viewport_height,
    lv_color_t color)
{
    if(scrollbar == NULL || scrollbar->root == NULL || viewport_height <= 0) return;
    if(content_height < viewport_height) content_height = viewport_height;
    int32_t thumb_h = (scrollbar->track_height * viewport_height) / content_height;
    if(thumb_h < SCROLLBAR_THUMB_MIN_H) thumb_h = SCROLLBAR_THUMB_MIN_H;
    if(thumb_h > scrollbar->track_height) thumb_h = scrollbar->track_height;
    int32_t maximum = content_height - viewport_height;
    if(scroll_y < 0) scroll_y = 0;
    if(scroll_y > maximum) scroll_y = maximum;
    int32_t thumb_y = maximum > 0 ?
        ((scrollbar->track_height - thumb_h) * scroll_y) / maximum : 0;
    lv_obj_set_y(scrollbar->thumb, thumb_y);
    lv_obj_set_height(scrollbar->thumb, thumb_h);
    if(!lv_color_eq(lv_obj_get_style_bg_color(scrollbar->thumb, 0), color)) {
        lv_obj_set_style_bg_color(scrollbar->thumb, color, 0);
    }
}

static const char *voice_phase_text(sv_host_voice_phase_t phase)
{
    switch(phase) {
    case SV_HOST_VOICE_LISTENING:
        return "Listening";
    case SV_HOST_VOICE_RECORDING:
        return "Speaking";
    case SV_HOST_VOICE_TRANSCRIBING:
        return "Transcribing";
    case SV_HOST_VOICE_FAILED:
        return "Voice unavailable";
    case SV_HOST_VOICE_TRANSCRIPT_READY:
        return "Transcript ready";
    case SV_HOST_VOICE_SUBMITTING:
        return "Submitting";
    case SV_HOST_VOICE_NONE:
    default:
        return "Voice";
    }
}

static const char *voice_fallback_text(sv_host_voice_phase_t phase)
{
    switch(phase) {
    case SV_HOST_VOICE_LISTENING:
        return "Waiting for speech from the active voice session.";
    case SV_HOST_VOICE_RECORDING:
        return "Speech is being captured by the authoritative voice session.";
    case SV_HOST_VOICE_TRANSCRIBING:
        return "The captured speech is being transcribed.";
    case SV_HOST_VOICE_FAILED:
        return "The voice session reported a transcription failure.";
    case SV_HOST_VOICE_TRANSCRIPT_READY:
        return "The transcript is ready for review.";
    case SV_HOST_VOICE_SUBMITTING:
        return "The transcript is being submitted.";
    case SV_HOST_VOICE_NONE:
    default:
        return "No active voice session.";
    }
}

static lv_color_t voice_color(sv_host_voice_phase_t phase)
{
    switch(phase) {
    case SV_HOST_VOICE_RECORDING:
    case SV_HOST_VOICE_TRANSCRIPT_READY:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_DONE);
    case SV_HOST_VOICE_FAILED:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ERROR);
    case SV_HOST_VOICE_LISTENING:
    case SV_HOST_VOICE_TRANSCRIBING:
    case SV_HOST_VOICE_SUBMITTING:
    case SV_HOST_VOICE_NONE:
    default:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WORKING);
    }
}

static void set_voice_light_level(void *target, int32_t level)
{
    sv_dashboard_lvgl_voice_panel_t *panel = target;
    if(panel == NULL || panel->halo == NULL) return;
    if(level < 0) level = 0;
    if(level > LV_OPA_COVER) level = LV_OPA_COVER;
    lv_obj_set_style_bg_opa(panel->halo, (lv_opa_t)(level / 3), 0);
    lv_obj_set_style_shadow_opa(panel->halo, (lv_opa_t)(level / 2), 0);
}

bool sv_dashboard_lvgl_voice_panel_create(
    sv_dashboard_lvgl_voice_panel_t *panel,
    lv_obj_t *parent,
    const lv_font_t *phase_font,
    const lv_font_t *body_font,
    int32_t width)
{
    if(panel == NULL || parent == NULL || width < 320) return false;
    memset(panel, 0, sizeof(*panel));
    panel->root = plain_object(parent);
    if(panel->root == NULL) return false;
    lv_obj_set_size(panel->root, width, 520);

    panel->halo = plain_object(panel->root);
    if(panel->halo == NULL) return false;
    lv_obj_set_pos(panel->halo,
                   VOICE_LIGHT_CENTER_X - VOICE_LIGHT_HALO_SIZE / 2,
                   22);
    lv_obj_set_size(panel->halo, VOICE_LIGHT_HALO_SIZE, VOICE_LIGHT_HALO_SIZE);
    lv_obj_set_style_radius(panel->halo, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_shadow_width(panel->halo, 42, 0);
    lv_obj_set_style_shadow_spread(panel->halo, 8, 0);

    panel->ring = plain_object(panel->root);
    if(panel->ring == NULL) return false;
    lv_obj_set_pos(panel->ring,
                   VOICE_LIGHT_CENTER_X - VOICE_LIGHT_RING_SIZE / 2,
                   22 + (VOICE_LIGHT_HALO_SIZE - VOICE_LIGHT_RING_SIZE) / 2);
    lv_obj_set_size(panel->ring, VOICE_LIGHT_RING_SIZE, VOICE_LIGHT_RING_SIZE);
    lv_obj_set_style_radius(panel->ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(panel->ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(panel->ring, 2, 0);

    panel->core = plain_object(panel->root);
    if(panel->core == NULL) return false;
    lv_obj_set_pos(panel->core,
                   VOICE_LIGHT_CENTER_X - VOICE_LIGHT_CORE_SIZE / 2,
                   22 + (VOICE_LIGHT_HALO_SIZE - VOICE_LIGHT_CORE_SIZE) / 2);
    lv_obj_set_size(panel->core, VOICE_LIGHT_CORE_SIZE, VOICE_LIGHT_CORE_SIZE);
    lv_obj_set_style_radius(panel->core, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_shadow_width(panel->core, 22, 0);

    panel->phase = label(panel->root, phase_font,
                         lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT));
    if(panel->phase == NULL) return false;
    lv_obj_set_pos(panel->phase, 0, 212);
    lv_obj_set_size(panel->phase, width, 48);
    lv_obj_set_style_text_align(panel->phase, LV_TEXT_ALIGN_CENTER, 0);

    panel->transcript = label(panel->root, body_font,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY));
    if(panel->transcript == NULL) return false;
    lv_label_set_long_mode(panel->transcript, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(panel->transcript, 8, 0);
    lv_obj_set_pos(panel->transcript, 32, 286);
    lv_obj_set_size(panel->transcript, width - 64, 220);
    panel->voice_phase = SV_HOST_VOICE_NONE;
    panel->initialized = true;
    return true;
}

int32_t sv_dashboard_lvgl_voice_panel_render(
    sv_dashboard_lvgl_voice_panel_t *panel,
    sv_host_voice_phase_t phase,
    const char *transcript,
    bool reduced_motion,
    uint32_t now_ms)
{
    if(panel == NULL || !panel->initialized) return 0;
    lv_color_t color = voice_color(phase);
    lv_obj_set_style_bg_color(panel->halo, color, 0);
    lv_obj_set_style_shadow_color(panel->halo, color, 0);
    lv_obj_set_style_border_color(panel->ring, color, 0);
    lv_obj_set_style_border_opa(panel->ring, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(panel->core, color, 0);
    lv_obj_set_style_bg_opa(panel->core, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_color(panel->core, color, 0);
    lv_obj_set_style_shadow_opa(panel->core, LV_OPA_60, 0);
    lv_obj_set_style_text_color(panel->phase, color, 0);
    set_cached_label(panel->phase,
                     panel->phase_text,
                     sizeof(panel->phase_text),
                     voice_phase_text(phase));
    set_cached_label(panel->transcript,
                     panel->transcript_text,
                     sizeof(panel->transcript_text),
                     transcript != NULL && transcript[0] != '\0' ?
                         transcript : voice_fallback_text(phase));

    bool phase_changed = panel->voice_phase != phase ||
                         panel->reduced_motion != reduced_motion;
    if(phase_changed) {
        panel->motion_started_ms = now_ms;
        if(reduced_motion || phase == SV_HOST_VOICE_TRANSCRIPT_READY ||
           phase == SV_HOST_VOICE_FAILED || phase == SV_HOST_VOICE_NONE) {
            set_voice_light_level(panel, 180);
        } else {
            set_voice_light_level(panel, 96);
        }
    }
    panel->voice_phase = phase;
    panel->reduced_motion = reduced_motion;
    return 520;
}

bool sv_dashboard_lvgl_voice_panel_motion_active(
    const sv_dashboard_lvgl_voice_panel_t *panel)
{
    if(panel == NULL || panel->reduced_motion ||
       !SV_DASHBOARD_LVGL_PERIODIC_GLOW_ENABLED) return false;
    return panel->voice_phase == SV_HOST_VOICE_RECORDING ||
           panel->voice_phase == SV_HOST_VOICE_LISTENING ||
           panel->voice_phase == SV_HOST_VOICE_TRANSCRIBING ||
           panel->voice_phase == SV_HOST_VOICE_SUBMITTING;
}

void sv_dashboard_lvgl_voice_panel_step(
    sv_dashboard_lvgl_voice_panel_t *panel,
    uint32_t now_ms,
    bool periodic_enabled)
{
    if(panel == NULL || !panel->initialized) return;
    if(!sv_dashboard_lvgl_voice_panel_motion_active(panel) ||
       !periodic_enabled) {
        set_voice_light_level(panel, 180);
        return;
    }
    uint32_t period_ms = panel->voice_phase == SV_HOST_VOICE_TRANSCRIBING ?
        2000U : 1600U;
    uint16_t linear = sv_dashboard_motion_periodic_triangle_q16(
        now_ms - panel->motion_started_ms, period_ms);
    uint16_t eased = sv_dashboard_motion_ease_q16(
        SV_DASHBOARD_MOTION_EASE_IN_OUT, linear);
    set_voice_light_level(
        panel, sv_dashboard_motion_lerp(96, 210, eased));
}

void sv_dashboard_lvgl_voice_panel_set_hidden(
    sv_dashboard_lvgl_voice_panel_t *panel,
    bool hidden)
{
    if(panel == NULL || panel->root == NULL) return;
    if(hidden) {
        /* A hidden panel must restart its presentation pulse when re-entered. */
        panel->voice_phase = SV_HOST_VOICE_NONE;
        lv_obj_add_flag(panel->root, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(panel->root, LV_OBJ_FLAG_HIDDEN);
    }
}
