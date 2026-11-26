#include "slashvibe_dashboard_lvgl_task_row.h"

#include <string.h>

#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"

static lv_obj_t *plain_object(lv_obj_t *parent)
{
    lv_obj_t *object = sv_lvgl_create(
        parent, SV_LVGL_CREATE_OBJECT);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

static const lv_font_t *font_or_default(const lv_font_t *font)
{
    return font != NULL ? font : LV_FONT_DEFAULT;
}

static int32_t slot_y(uint8_t slot_index)
{
    return SV_DASHBOARD_LVGL_ROW_Y +
        (int32_t)slot_index * SV_DASHBOARD_LVGL_ROW_STEP;
}

static void present_y(sv_dashboard_lvgl_task_row_t *row, int32_t y)
{
    if(row == NULL || row->container == NULL) return;
    if(row->presented_y_initialized && row->presented_y == y) return;
    lv_obj_set_y(row->container, y);
    row->presented_y = y;
    row->presented_y_initialized = true;
}

static lv_obj_t *create_label(lv_obj_t *parent,
                              const lv_font_t *font,
                              uint32_t color)
{
    lv_obj_t *label = sv_lvgl_create(
        parent, SV_LVGL_CREATE_LABEL);
    if(label == NULL) return NULL;
    lv_obj_remove_style_all(label);
    lv_obj_set_style_text_font(label, font_or_default(font), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_opa(label, LV_OPA_COVER, 0);
    lv_label_set_text(label, "");
    return label;
}

static bool cache_text(char *cache, size_t capacity, const char *text)
{
    if(cache == NULL || capacity == 0U) return false;
    if(text == NULL) text = "";
    if(strcmp(cache, text) == 0) return false;

    size_t length = strlen(text);
    if(length >= capacity) length = capacity - 1U;
    memcpy(cache, text, length);
    cache[length] = '\0';
    return true;
}

static const char *status_label(sv_host_task_state_t state)
{
    switch(state) {
    case SV_HOST_TASK_RUN: return "WORKING";
    case SV_HOST_TASK_CHECK: return "READY";
    case SV_HOST_TASK_INPUT:
    case SV_HOST_TASK_APPROVE: return "WAITING";
    case SV_HOST_TASK_ERROR: return "ERROR";
    case SV_HOST_TASK_IDLE: return "IDLE";
    case SV_HOST_TASK_UNKNOWN:
    default: return "UNKNOWN";
    }
}

static lv_color_t status_color(sv_host_task_state_t state)
{
    return lv_color_hex(sv_dashboard_lvgl_task_status_color_rgb(state));
}

static lv_color_t marker_color(sv_host_task_state_t state)
{
    return lv_color_hex(sv_dashboard_lvgl_task_marker_color_rgb(state));
}

static void draw_row_surface(lv_event_t *event)
{
    sv_dashboard_lvgl_task_row_t *row = lv_event_get_user_data(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    if(row == NULL || row->surface == NULL || layer == NULL) return;

    lv_area_t bounds;
    lv_obj_get_coords(row->surface, &bounds);

    lv_draw_rect_dsc_t draw;
    lv_draw_rect_dsc_init(&draw);
    draw.bg_opa = LV_OPA_COVER;
    draw.radius = SV_DASHBOARD_LVGL_ROW_RADIUS;

    /* The status area shares the same retained surface as the body. Drawing
     * the base plus two opaque solid rectangles preserves the exact hard split
     * and outer radii without paying LVGL's per-pixel gradient interpolation
     * cost while the full row track is moving. */
    lv_area_t status = bounds;
    status.x2 = status.x1 + SV_DASHBOARD_LVGL_STATUS_PANEL_W +
                SV_DASHBOARD_LVGL_ROW_RADIUS - 1;
    draw.bg_color = lv_color_hex(SV_DASHBOARD_LVGL_COLOR_STATUS_PANEL);
    lv_draw_rect(layer, &draw, &status);

    lv_area_t seam = status;
    seam.x1 = bounds.x1 + SV_DASHBOARD_LVGL_STATUS_PANEL_W;
    draw.radius = 0;
    draw.bg_color = row->surface_body_color;
    lv_draw_rect(layer, &draw, &seam);
}

static void apply_marker_scale(sv_dashboard_lvgl_task_row_t *row)
{
    sv_dashboard_lvgl_status_glow_set_scale(
        &row->marker,
        SV_DASHBOARD_LVGL_MARKER_HALO_SCALE,
        SV_DASHBOARD_LVGL_MARKER_CORE_SCALE);
}

static void start_marker_motion(sv_dashboard_lvgl_task_row_t *row,
                                sv_host_task_state_t state,
                                uint32_t now_ms)
{
    uint32_t period_ms = 0U;
    uint8_t repeat_count = 0U;
    lv_opa_t minimum = SV_DASHBOARD_LVGL_STATUS_ACTIVE_MIN_OPA;
    lv_opa_t maximum = SV_DASHBOARD_LVGL_STATUS_ACTIVE_MAX_OPA;
    switch(state) {
    case SV_HOST_TASK_RUN:
        period_ms = 2400U;
        repeat_count = UINT8_MAX;
        break;
    case SV_HOST_TASK_INPUT:
    case SV_HOST_TASK_APPROVE:
        period_ms = 3000U;
        repeat_count = UINT8_MAX;
        break;
    case SV_HOST_TASK_CHECK:
        period_ms = 2000U;
        repeat_count = 1U;
        break;
    case SV_HOST_TASK_ERROR:
        period_ms = 1600U;
        repeat_count = 2U;
        break;
    case SV_HOST_TASK_IDLE:
    case SV_HOST_TASK_UNKNOWN:
    default:
        break;
    }
    sv_dashboard_lvgl_status_glow_start(
        &row->marker,
        period_ms,
        repeat_count,
        minimum,
        maximum,
        now_ms);
    row->motion_suspended = false;
}

static void apply_visual_state(sv_dashboard_lvgl_task_row_t *row,
                               bool selected,
                               sv_host_task_state_t state,
                               bool restart_marker,
                               uint32_t now_ms)
{
    lv_color_t glow_color = marker_color(state);
    lv_obj_set_style_text_color(row->title,
                                lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT), 0);
    lv_obj_set_style_text_color(row->title_selected,
                                lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT), 0);
    sv_dashboard_lvgl_status_glow_set_center(
        &row->marker,
        SV_DASHBOARD_LVGL_ROW_MARKER_CENTER_X,
        SV_DASHBOARD_LVGL_ROW_MARKER_CENTER_Y);
    sv_dashboard_lvgl_status_glow_set_color(&row->marker, glow_color);
    if(restart_marker) start_marker_motion(row, state, now_ms);
    row->selected = selected;
    row->state = state;
    apply_marker_scale(row);
}

static void apply_focus_presentation(sv_dashboard_lvgl_task_row_t *row,
                                     uint16_t mix_q16)
{
    if(row->focus_mix_q16 != mix_q16) {
        /* Keep both glyph layers visible around the hand-off. Strictly
         * complementary opacity makes differently shaped regular/bold glyphs
         * lose apparent luminance at mid-transition and read as a flash. The
         * incoming layer reaches full opacity before the outgoing layer has
         * fully disappeared, yielding a 40% overlap inside the typography
         * phase while preserving exact endpoint states. */
        const uint32_t ramp_span_q16 = 45875U; /* 70% of UINT16_MAX. */
        uint32_t selected_scaled =
            ((uint32_t)mix_q16 * LV_OPA_COVER) / ramp_span_q16;
        uint32_t regular_distance = UINT16_MAX - (uint32_t)mix_q16;
        uint32_t regular_scaled =
            (regular_distance * LV_OPA_COVER) / ramp_span_q16;
        uint8_t selected_opa = selected_scaled >= LV_OPA_COVER ?
            LV_OPA_COVER : (uint8_t)selected_scaled;
        uint8_t regular_opa = regular_scaled >= LV_OPA_COVER ?
            LV_OPA_COVER : (uint8_t)regular_scaled;
        if(row->title_regular_opa != regular_opa) {
            lv_obj_set_style_text_opa(row->title, regular_opa, 0);
            if(regular_opa == LV_OPA_TRANSP) {
                lv_obj_add_flag(row->title, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_clear_flag(row->title, LV_OBJ_FLAG_HIDDEN);
            }
            row->title_regular_opa = regular_opa;
        }
        if(row->title_selected_opa != selected_opa) {
            lv_obj_set_style_text_opa(row->title_selected, selected_opa, 0);
            if(selected_opa == LV_OPA_TRANSP) {
                lv_obj_add_flag(row->title_selected, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_clear_flag(row->title_selected, LV_OBJ_FLAG_HIDDEN);
            }
            row->title_selected_opa = selected_opa;
        }
        row->focus_mix_q16 = mix_q16;
    }
    /* Only typography follows the per-frame transfer. Keeping the surface at
     * its semantic endpoint avoids repainting two full-width rows throughout
     * the latter half of every selection move. */
    uint16_t surface_mix_q16 = row->selected ? UINT16_MAX : 0U;
    if(row->focus_surface_mix_q16 != surface_mix_q16) {
        row->surface_body_color = lv_color_mix(
            lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ROW_SELECTED),
            lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ROW),
            surface_mix_q16 == UINT16_MAX ? LV_OPA_COVER :
                (uint8_t)(surface_mix_q16 >> 8U));
        lv_obj_set_style_bg_color(row->surface,
                                  row->surface_body_color, 0);
        row->focus_surface_mix_q16 = surface_mix_q16;
    }
}

bool sv_dashboard_lvgl_task_row_create(
    sv_dashboard_lvgl_task_row_t *row,
    lv_obj_t *content_parent,
    uint8_t index,
    const sv_dashboard_lvgl_task_row_config_t *config)
{
    if(row == NULL || content_parent == NULL || config == NULL ||
       index >= SLASHVIBE_APP_MAX_TASKS) return false;
    memset(row, 0, sizeof(*row));
    row->slot_index = index;
    row->reduced_motion = config->reduced_motion;
    row->container = plain_object(content_parent);
    if(row->container == NULL) return false;
    lv_obj_set_pos(row->container,
                   SV_DASHBOARD_LVGL_ROW_X,
                   slot_y(index));
    sv_dashboard_motion_track_set(&row->position_motion, slot_y(index));
    row->presented_y = slot_y(index);
    row->presented_y_initialized = true;
    lv_obj_set_size(row->container,
                    SV_DASHBOARD_LVGL_ROW_W,
                    SV_DASHBOARD_LVGL_ROW_H);
    lv_obj_add_flag(row->container, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_style_transform_pivot_x(
        row->container, SV_DASHBOARD_LVGL_ROW_W / 2, 0);
    lv_obj_set_style_transform_pivot_y(
        row->container, SV_DASHBOARD_LVGL_ROW_H / 2, 0);

    row->surface = plain_object(row->container);
    if(row->surface == NULL) goto fail;
    lv_obj_set_pos(row->surface, 0, 0);
    lv_obj_set_size(row->surface,
                    SV_DASHBOARD_LVGL_ROW_W,
                    SV_DASHBOARD_LVGL_ROW_H);
    row->surface_body_color = lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ROW);
    lv_obj_set_style_radius(row->surface, SV_DASHBOARD_LVGL_ROW_RADIUS, 0);
    lv_obj_set_style_bg_color(row->surface, row->surface_body_color, 0);
    lv_obj_set_style_bg_opa(row->surface, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(row->surface, draw_row_surface,
                        LV_EVENT_DRAW_MAIN_END, row);

    lv_obj_set_style_radius(row->container, SV_DASHBOARD_LVGL_ROW_RADIUS, 0);
    lv_obj_set_style_bg_opa(row->container, LV_OPA_TRANSP, 0);

    if(!sv_dashboard_lvgl_status_glow_create_centered(
           &row->marker, row->surface,
           SV_DASHBOARD_LVGL_ROW_MARKER_CENTER_X,
           SV_DASHBOARD_LVGL_ROW_MARKER_CENTER_Y)) goto fail;
    if(!sv_dashboard_lvgl_text_roll_create(
           &row->status_roll,
           row->surface,
           config->status,
           SV_DASHBOARD_LVGL_STATUS_W,
           32)) goto fail;
    row->status = row->status_roll.root;
    lv_obj_set_pos(row->status,
                   SV_DASHBOARD_LVGL_STATUS_X,
                   SV_DASHBOARD_LVGL_STATUS_Y);
    lv_obj_set_size(row->status, SV_DASHBOARD_LVGL_STATUS_W, 32);

    row->title = create_label(row->surface,
                              config->title,
                              SV_DASHBOARD_LVGL_COLOR_TEXT);
    if(row->title == NULL) goto fail;
    lv_label_set_long_mode(row->title, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(row->title,
                   SV_DASHBOARD_LVGL_TITLE_X,
                   SV_DASHBOARD_LVGL_TITLE_Y);
    lv_obj_set_size(row->title, SV_DASHBOARD_LVGL_TITLE_W, 40);
    row->title_font = font_or_default(config->title);
    row->title_selected_font = font_or_default(config->title_selected);
    lv_obj_set_style_text_font(row->title, row->title_font, 0);
    row->title_selected = create_label(row->surface,
                                       row->title_selected_font,
                                       SV_DASHBOARD_LVGL_COLOR_TEXT);
    if(row->title_selected == NULL) goto fail;
    lv_label_set_long_mode(row->title_selected, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(row->title_selected,
                   SV_DASHBOARD_LVGL_TITLE_X,
                   SV_DASHBOARD_LVGL_TITLE_Y);
    lv_obj_set_size(row->title_selected, SV_DASHBOARD_LVGL_TITLE_W, 40);

    sv_dashboard_lvgl_status_glow_configure_breathing(
        &row->marker,
        config->breathing,
        index,
        config->reduced_motion);
    row->focus_mix_q16 = UINT16_MAX;
    row->focus_surface_mix_q16 = UINT16_MAX;
    row->title_regular_opa = UINT8_MAX;
    row->title_selected_opa = UINT8_MAX;
    apply_focus_presentation(row, 0U);
    sv_dashboard_lvgl_task_row_present_horizontal_offset(row, 0);
    sv_dashboard_lvgl_task_row_settle_intro(row);
    lv_obj_add_flag(row->container, LV_OBJ_FLAG_HIDDEN);
    return true;

fail:
    if(row->container != NULL) {
        lv_obj_delete(row->container);
    }
    memset(row, 0, sizeof(*row));
    return false;
}

void sv_dashboard_lvgl_task_row_render(
    sv_dashboard_lvgl_task_row_t *row,
    const sv_dashboard_lvgl_task_row_view_t *view,
    uint32_t now_ms)
{
    if(row == NULL || view == NULL || row->container == NULL) return;
    bool task_changed = row->task_id != view->task_id;
    bool semantic_state_changed = task_changed ||
                                  row->state != view->state;
    bool visual_state_changed = semantic_state_changed ||
                                row->selected != view->selected;
    row->task_id = view->task_id;
    if(lv_obj_has_flag(row->container, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_clear_flag(row->container, LV_OBJ_FLAG_HIDDEN);
    }
    if(visual_state_changed) {
        apply_visual_state(row, view->selected, view->state,
                           semantic_state_changed, now_ms);
    }
    apply_focus_presentation(row, view->focus_mix_q16);
    const char *status = view->status != NULL ? view->status :
                                                status_label(view->state);
    bool status_changed = cache_text(row->status_text,
                                     sizeof(row->status_text), status);
    bool status_animation_needs_commit = !view->animate_status &&
        sv_dashboard_lvgl_text_roll_active(&row->status_roll);
    if(status_changed || semantic_state_changed ||
       status_animation_needs_commit) {
        sv_dashboard_lvgl_text_roll_set(
            &row->status_roll,
            row->status_text,
            status_color(view->state),
            now_ms,
            /* A recycled row must never display the previous task's state. */
            view->animate_status && !task_changed && row->status_roll.initialized &&
                !row->reduced_motion);
    }
    const char *title = view->title != NULL && view->title[0] != '\0' ?
        view->title : "Untitled task";
    if(cache_text(row->title_text, sizeof(row->title_text), title)) {
        lv_label_set_text(row->title, row->title_text);
        lv_label_set_text(row->title_selected, row->title_text);
    }
}

void sv_dashboard_lvgl_task_row_step_motion(
    sv_dashboard_lvgl_task_row_t *row,
    uint32_t now_ms,
    bool marker_periodic_enabled)
{
    if(row == NULL || row->task_id == 0U) return;
    if(row->motion_suspended) start_marker_motion(row, row->state, now_ms);
    sv_dashboard_lvgl_status_glow_step(
        &row->marker, now_ms, marker_periodic_enabled);
    sv_dashboard_lvgl_text_roll_step(&row->status_roll, now_ms);
}

bool sv_dashboard_lvgl_task_row_marker_motion_active(
    const sv_dashboard_lvgl_task_row_t *row)
{
    return row != NULL && row->task_id != 0U &&
           sv_dashboard_lvgl_status_glow_is_active(&row->marker);
}

void sv_dashboard_lvgl_task_row_suspend_motion(
    sv_dashboard_lvgl_task_row_t *row)
{
    if(row == NULL) return;
    sv_dashboard_lvgl_status_glow_stop(&row->marker);
    sv_dashboard_lvgl_text_roll_stop(&row->status_roll, 0U);
    row->motion_suspended = row->task_id != 0U;
}

void sv_dashboard_lvgl_task_row_suspend_motion_at(
    sv_dashboard_lvgl_task_row_t *row,
    uint32_t now_ms)
{
    if(row == NULL) return;
    sv_dashboard_lvgl_task_row_suspend_motion(row);
    sv_dashboard_lvgl_text_roll_stop(&row->status_roll, now_ms);
}

void sv_dashboard_lvgl_task_row_hide(sv_dashboard_lvgl_task_row_t *row)
{
    if(row == NULL) return;
    row->task_id = 0U;
    row->focus_mix_q16 = UINT16_MAX;
    row->focus_surface_mix_q16 = UINT16_MAX;
    apply_focus_presentation(row, 0U);
    sv_dashboard_lvgl_status_glow_stop(&row->marker);
    sv_dashboard_lvgl_task_row_settle_position(row);
    sv_dashboard_lvgl_task_row_present_horizontal_offset(row, 0);
    sv_dashboard_lvgl_task_row_settle_intro(row);
    row->motion_suspended = false;
    if(row->container != NULL &&
       !lv_obj_has_flag(row->container, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(row->container, LV_OBJ_FLAG_HIDDEN);
    }
}

void sv_dashboard_lvgl_task_row_set_slot(
    sv_dashboard_lvgl_task_row_t *row,
    uint8_t slot_index)
{
    if(row == NULL || slot_index >= SLASHVIBE_APP_MAX_TASKS) return;
    row->slot_index = slot_index;
    sv_dashboard_motion_track_set(&row->position_motion, slot_y(slot_index));
    present_y(row, slot_y(slot_index));
}

void sv_dashboard_lvgl_task_row_retarget_slot(
    sv_dashboard_lvgl_task_row_t *row,
    uint8_t slot_index,
    uint32_t now_ms,
    bool animate)
{
    if(row == NULL || slot_index >= SLASHVIBE_APP_MAX_TASKS) return;
    int32_t current = sv_dashboard_motion_track_sample(
        &row->position_motion, now_ms);
    int32_t target = slot_y(slot_index);
    row->slot_index = slot_index;
    if(row->position_motion.to == target) {
        present_y(row, current);
        return;
    }
    sv_dashboard_motion_track_retarget(
        &row->position_motion,
        current,
        target,
        now_ms,
        SV_DASHBOARD_MOTION_ROW_REORDER_MS,
        SV_DASHBOARD_MOTION_EASE_STANDARD,
        row->reduced_motion || !animate);
    present_y(row, sv_dashboard_motion_track_sample(
        &row->position_motion, now_ms));
}

void sv_dashboard_lvgl_task_row_step_position(
    sv_dashboard_lvgl_task_row_t *row,
    uint32_t now_ms)
{
    if(row == NULL || row->container == NULL) return;
    present_y(row, sv_dashboard_motion_track_sample(
        &row->position_motion, now_ms));
}

void sv_dashboard_lvgl_task_row_settle_position(
    sv_dashboard_lvgl_task_row_t *row)
{
    if(row == NULL) return;
    int32_t target = slot_y(row->slot_index);
    sv_dashboard_motion_track_set(&row->position_motion, target);
    present_y(row, target);
}

bool sv_dashboard_lvgl_task_row_position_motion_active(
    const sv_dashboard_lvgl_task_row_t *row)
{
    return row != NULL && row->task_id != 0U &&
           row->position_motion.active;
}

int32_t sv_dashboard_lvgl_task_row_presented_y(
    const sv_dashboard_lvgl_task_row_t *row)
{
    if(row == NULL) return 0;
    return row->presented_y_initialized ? row->presented_y :
        slot_y(row->slot_index);
}

void sv_dashboard_lvgl_task_row_present_horizontal_offset(
    sv_dashboard_lvgl_task_row_t *row,
    int32_t offset_x)
{
    if(row == NULL || row->container == NULL) return;
    if(row->presentation_x_initialized &&
       row->presentation_x == offset_x) return;
    lv_obj_set_style_translate_x(row->container, offset_x, 0);
    row->presentation_x = offset_x;
    row->presentation_x_initialized = true;
}

void sv_dashboard_lvgl_task_row_present_intro(
    sv_dashboard_lvgl_task_row_t *row,
    int32_t offset_y,
    lv_opa_t opacity,
    uint16_t scale)
{
    if(row == NULL || row->container == NULL) return;
    if(!row->intro_presentation_initialized || row->intro_y != offset_y) {
        lv_obj_set_style_translate_y(row->container, offset_y, 0);
        row->intro_y = offset_y;
    }
    if(!row->intro_presentation_initialized || row->intro_opa != opacity) {
        lv_obj_set_style_opa(row->container, opacity, 0);
        row->intro_opa = opacity;
    }
    if(!row->intro_presentation_initialized || row->intro_scale != scale) {
        lv_obj_set_style_transform_scale(row->container, scale, 0);
        row->intro_scale = scale;
    }
    row->intro_presentation_initialized = true;
}

void sv_dashboard_lvgl_task_row_settle_intro(
    sv_dashboard_lvgl_task_row_t *row)
{
    sv_dashboard_lvgl_task_row_present_intro(
        row, 0, LV_OPA_COVER, LV_SCALE_NONE);
}

void sv_dashboard_lvgl_task_row_deinit(sv_dashboard_lvgl_task_row_t *row)
{
    if(row == NULL) return;
    sv_dashboard_lvgl_text_roll_deinit(&row->status_roll);
    memset(row, 0, sizeof(*row));
}
