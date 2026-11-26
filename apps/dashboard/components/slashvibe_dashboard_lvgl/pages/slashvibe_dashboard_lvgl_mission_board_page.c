#include "slashvibe_dashboard_lvgl_mission_board_page.h"

#include <stdio.h>
#include <string.h>

#include "slashvibe_token_metric_presentation.h"
#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"

enum {
    MISSION_INTRO_HEADER_FROM_X = -800,
    MISSION_INTRO_HEADER_MS = 700,
    MISSION_INTRO_ROW_FROM_Y = 36,
    MISSION_INTRO_ROW_FROM_SCALE = 241,
    MISSION_INTRO_ROW_DELAY_MS = 300,
    MISSION_INTRO_ROW_STAGGER_MS = 140,
    MISSION_INTRO_ROW_MS = 420,
    MISSION_INTRO_SELECTION_MS = 180,
    MISSION_SELECTED_ROW_BUMP_MAX_PX = 10,
};

static lv_opa_t multiply_opacity(lv_opa_t first, lv_opa_t second)
{
    return (lv_opa_t)(((uint16_t)first * second + LV_OPA_COVER / 2U) /
                      LV_OPA_COVER);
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

static const lv_font_t *font_or_default(const lv_font_t *font)
{
    return font != NULL ? font : LV_FONT_DEFAULT;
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

static void style_root(lv_obj_t *root)
{
    lv_obj_set_size(root, SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_SCREEN_H);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root, lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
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

static void set_cached_label(lv_obj_t *label,
                             char *cache,
                             size_t capacity,
                             const char *text)
{
    if(label != NULL && cache_text(cache, capacity, text)) {
        lv_label_set_text(label, cache);
    }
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

static uint8_t target_window_start(uint8_t focus_index,
                                   uint8_t count,
                                   uint8_t current_start,
                                   int direction)
{
    if(count <= SV_DASHBOARD_LVGL_VISIBLE_ROWS || focus_index == UINT8_MAX) {
        return 0U;
    }
    uint8_t maximum = (uint8_t)(count - SV_DASHBOARD_LVGL_VISIBLE_ROWS);
    uint8_t start = current_start < maximum ? current_start : maximum;
    /* Keep one context row ahead of navigation, without scrolling backwards
     * on reversal or introducing empty space at either end. */
    if(direction < 0 && focus_index < start + 1U) {
        return focus_index > 0U ? focus_index - 1U : 0U;
    }
    if(direction > 0 && focus_index > start + 2U) {
        uint8_t target = focus_index - 2U;
        return target < maximum ? target : maximum;
    }
    if(focus_index < start) return focus_index;
    if(focus_index >= (uint8_t)(start + SV_DASHBOARD_LVGL_VISIBLE_ROWS)) {
        return (uint8_t)(focus_index - SV_DASHBOARD_LVGL_VISIBLE_ROWS + 1U);
    }
    return start;
}

static int32_t row_selection_y(
    const sv_dashboard_lvgl_task_row_t *row)
{
    return sv_dashboard_lvgl_task_row_presented_y(row);
}

static void sample_row_positions(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms)
{
    if(page == NULL) return;
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        sv_dashboard_lvgl_task_row_step_position(&page->rows[index], now_ms);
    }
}

static bool valid_row_index(int row_index)
{
    return row_index >= 0 && row_index < SLASHVIBE_APP_MAX_TASKS;
}

static int32_t presented_motion_y(const sv_dashboard_motion_track_t *motion,
                                  const lv_obj_t *object)
{
    return motion != NULL && motion->sample_initialized ?
        motion->last_sample_value : lv_obj_get_y(object);
}

static void present_viewport_y(sv_dashboard_lvgl_mission_board_page_t *page,
                               int32_t y)
{
    if(page == NULL || page->viewport == NULL) return;
    if(page->viewport_presented_y_initialized &&
       page->viewport_presented_y == y) return;
    lv_obj_set_y(page->viewport, y);
    page->viewport_presented_y = y;
    page->viewport_presented_y_initialized = true;
}

static void present_track_y(sv_dashboard_lvgl_mission_board_page_t *page,
                            int32_t y)
{
    if(page == NULL || page->track == NULL) return;
    if(page->track_presented_y_initialized &&
       page->track_presented_y == y) return;
    lv_obj_set_y(page->track, y);
    page->track_presented_y = y;
    page->track_presented_y_initialized = true;
}

static void set_hidden(lv_obj_t *object, bool hidden)
{
    if(object == NULL || lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN) == hidden) {
        return;
    }
    if(hidden) lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
}

static void present_list_presentation(
    sv_dashboard_lvgl_mission_board_page_t *page,
    int32_t translate_x,
    lv_opa_t opacity)
{
    if(page == NULL || page->viewport == NULL) return;
    if(!page->list_presentation_initialized ||
       page->presented_list_translate_x != translate_x) {
        lv_obj_set_style_translate_x(page->viewport, translate_x, 0);
        if(page->empty_label != NULL) {
            lv_obj_set_style_translate_x(page->empty_label, translate_x, 0);
        }
        page->presented_list_translate_x = translate_x;
    }
    if(!page->list_presentation_initialized ||
       page->presented_list_opa != opacity) {
        lv_obj_set_style_opa(page->viewport, opacity, 0);
        if(page->empty_label != NULL) {
            lv_obj_set_style_opa(page->empty_label, opacity, 0);
        }
        page->presented_list_opa = opacity;
    }
    page->list_presentation_initialized = true;
}

static void present_header_intro(
    sv_dashboard_lvgl_mission_board_page_t *page,
    int32_t translate_x,
    lv_opa_t intro_opacity)
{
    if(page == NULL || page->header_content == NULL) return;
    lv_opa_t opacity = multiply_opacity(
        intro_opacity, page->header_presentation_opa);
    if(page->intro_header_x != translate_x) {
        lv_obj_set_style_translate_x(page->header_content, translate_x, 0);
        page->intro_header_x = translate_x;
    }
    if(!page->header_presentation_initialized ||
       page->presented_header_opa != opacity) {
        lv_obj_set_style_opa(page->header_content, opacity, 0);
        page->presented_header_opa = opacity;
    }
    page->intro_header_opa = intro_opacity;
    page->header_presentation_initialized = true;
}

static void settle_selection_transfer(
    sv_dashboard_lvgl_mission_board_page_t *page,
    int target_row)
{
    page->selection_transfer_active = false;
    page->selection_source_row = UINT8_MAX;
    page->selection_target_row = valid_row_index(target_row) ?
        (uint8_t)target_row : UINT8_MAX;
    page->selection_source_task_id = 0U;
    page->selection_target_task_id = 0U;
    sv_dashboard_motion_track_set(
        &page->selection_motion,
        valid_row_index(target_row) ?
            row_selection_y(&page->rows[target_row]) : 0);
}

static void settle_selection_color(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t color_rgb)
{
    page->selection_color_from_rgb = color_rgb;
    page->selection_color_to_rgb = color_rgb;
    page->selection_color_rgb = color_rgb;
    sv_dashboard_motion_track_set(&page->selection_color_motion, 65535);
}

static uint32_t sample_selection_color(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms)
{
    uint16_t phase = (uint16_t)sv_dashboard_motion_track_sample(
        &page->selection_color_motion, now_ms);
    uint16_t color_phase = sv_dashboard_motion_quantize_phase(
        phase, SV_DASHBOARD_MOTION_RGB565_COLOR_STEPS);
    page->selection_color_rgb = sv_dashboard_motion_lerp_rgb24(
        page->selection_color_from_rgb,
        page->selection_color_to_rgb,
        color_phase);
    return page->selection_color_rgb;
}

static void retarget_selection_color(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t target_rgb,
    uint32_t now_ms,
    bool animate)
{
    uint32_t current_rgb = sample_selection_color(page, now_ms);
    if(!animate || current_rgb == target_rgb) {
        settle_selection_color(page, target_rgb);
        return;
    }
    page->selection_color_from_rgb = current_rgb;
    page->selection_color_to_rgb = target_rgb;
    sv_dashboard_motion_track_retarget(
        &page->selection_color_motion,
        0,
        65535,
        now_ms,
        SV_DASHBOARD_MOTION_SELECTION_TRANSFER_MS,
        SV_DASHBOARD_MOTION_EASE_STANDARD,
        false);
}

static uint16_t sample_token_transition(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms)
{
    if(page == NULL) return 0U;
    int32_t sampled_phase = sv_dashboard_motion_track_sample(
        &page->token_transition_motion, now_ms);
    if(sampled_phase < 0) sampled_phase = 0;
    if(sampled_phase > UINT16_MAX) sampled_phase = UINT16_MAX;
    uint16_t phase = (uint16_t)sampled_phase;
    page->token_transition_phase_q16 = phase;
    if(!page->token_transition_motion.active &&
       page->token_transition_active) {
        page->token_transition_active = false;
        page->token_transition_phase_q16 =
            page->token_transition_target_expanded ? 0U : UINT16_MAX;
    }
    return page->token_transition_phase_q16;
}

static void start_token_transition(
    sv_dashboard_lvgl_mission_board_page_t *page,
    bool expanded,
    uint32_t now_ms,
    bool animate)
{
    if(page == NULL || expanded == page->token_expanded) return;
    uint16_t current_phase = page->token_transition_active ?
        sample_token_transition(page, now_ms) :
        (page->token_expanded ? 0U : UINT16_MAX);
    page->token_transition_target_expanded = expanded;
    page->token_transition_generation++;
    if(page->config.reduced_motion || !animate) {
        sv_dashboard_motion_track_set(
            &page->token_transition_motion, expanded ? 0 : UINT16_MAX);
        page->token_transition_phase_q16 = expanded ? 0 : UINT16_MAX;
        page->token_transition_active = false;
    } else {
        sv_dashboard_motion_track_retarget(
            &page->token_transition_motion,
            current_phase,
            expanded ? 0 : UINT16_MAX,
            now_ms,
            SV_DASHBOARD_MOTION_STATE_MS,
            SV_DASHBOARD_MOTION_EASE_STANDARD,
            false);
        page->token_transition_phase_q16 = current_phase;
        page->token_transition_active =
            page->token_transition_motion.active;
    }
    page->token_expanded = expanded;
}

static lv_opa_t token_selection_opa(
    const sv_dashboard_lvgl_mission_board_page_t *page,
    bool focused)
{
    if(page == NULL || !focused) return LV_OPA_TRANSP;
    if(!page->token_transition_active) {
        return page->token_expanded ? LV_OPA_TRANSP : LV_OPA_COVER;
    }
    return (lv_opa_t)sv_dashboard_motion_lerp(
        LV_OPA_TRANSP, LV_OPA_COVER, page->token_transition_phase_q16);
}

static void present_selection(
    sv_dashboard_lvgl_mission_board_page_t *page,
    int target_row,
    bool moving,
    lv_opa_t opacity,
    uint32_t now_ms)
{
    if(page == NULL || page->selection_glow.root == NULL) return;

    page->selection_base_opa = opacity;
    lv_opa_t presented_opacity = multiply_opacity(
        multiply_opacity(opacity, page->selection_presentation_opa),
        page->intro_selection_opa);
    bool visible = valid_row_index(target_row) &&
        page->selection_presentation_visible &&
        page->intro_selection_visible &&
        presented_opacity > LV_OPA_TRANSP;
    if(!page->selection_visual_color_initialized ||
       page->selection_visual_color_rgb != page->selection_color_rgb) {
        sv_dashboard_lvgl_selection_glow_set_color(
            &page->selection_glow,
            lv_color_hex(page->selection_color_rgb));
        page->selection_visual_color_rgb = page->selection_color_rgb;
        page->selection_visual_color_initialized = true;
    }
    sv_dashboard_lvgl_selection_glow_set_selected_at(
        &page->selection_glow, visible, now_ms);
    sv_dashboard_lvgl_selection_glow_set_transfer_active(
        &page->selection_glow, visible && moving);
    if(!visible) {
        if(page->selection_visual_opa != LV_OPA_TRANSP) {
            lv_obj_set_style_opa(page->selection_glow.root,
                                 LV_OPA_TRANSP, 0);
            page->selection_visual_opa = LV_OPA_TRANSP;
        }
        return;
    }

    const int32_t x = SV_DASHBOARD_LVGL_ROW_X;
    const int32_t y = presented_motion_y(&page->viewport_motion,
                                         page->viewport) +
        presented_motion_y(&page->scroll_motion, page->track) +
        page->selection_visual_y;
    if(!page->selection_presented_geometry_initialized ||
       page->selection_presented_x != x || page->selection_presented_y != y) {
        lv_obj_set_pos(page->selection_glow.root, x, y);
        page->selection_presented_x = x;
        page->selection_presented_y = y;
        page->selection_presented_geometry_initialized = true;
    }
    if(page->selection_visual_opa != presented_opacity) {
        lv_obj_set_style_opa(page->selection_glow.root,
                             presented_opacity, 0);
        page->selection_visual_opa = presented_opacity;
    }
}

static int32_t anchored_selection_screen_y(
    const sv_dashboard_lvgl_mission_board_page_t *page,
    int target_row,
    uint32_t now_ms)
{
    if(page == NULL || !valid_row_index(target_row)) return 0;
    int32_t target_screen_y = page->viewport_motion.to +
        page->scroll_motion.to + row_selection_y(&page->rows[target_row]);
    uint16_t progress = sv_dashboard_motion_track_progress_q16(
        &page->selection_motion, now_ms);
    return sv_dashboard_motion_lerp(
        page->selection_screen_anchor_y,
        target_screen_y,
        sv_dashboard_motion_ease_q16(
            page->selection_motion.easing, progress));
}

static uint16_t token_focus_mix(
    const sv_dashboard_lvgl_mission_board_page_t *page,
    uint16_t fallback,
    bool focused)
{
    if(page == NULL || !focused || !page->token_transition_active) {
        return fallback;
    }
    return page->token_transition_phase_q16;
}

static void settle_focus_presentation(
    sv_dashboard_lvgl_mission_board_page_t *page,
    int target_row)
{
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        uint16_t target = valid_row_index(target_row) &&
                          index == (uint8_t)target_row ? 65535U : 0U;
        page->row_focus_mix_from[index] = target;
        page->row_focus_mix_to[index] = target;
        page->row_focus_mix[index] = target;
    }
    sv_dashboard_motion_track_set(&page->focus_style_motion, 65535);
}

static void retarget_focus_presentation(
    sv_dashboard_lvgl_mission_board_page_t *page,
    int target_row,
    uint32_t now_ms)
{
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        page->row_focus_mix_from[index] = page->row_focus_mix[index];
        page->row_focus_mix_to[index] = valid_row_index(target_row) &&
            index == (uint8_t)target_row ? UINT16_MAX : 0U;
    }
    sv_dashboard_motion_track_retarget(
        &page->focus_style_motion,
        0,
        UINT16_MAX,
        now_ms,
        SV_DASHBOARD_MOTION_SELECTION_TRANSFER_MS,
        SV_DASHBOARD_MOTION_EASE_FOLLOW,
        false);
}

static void sample_focus_presentation(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms)
{
    if(page == NULL || !page->focus_style_motion.active) return;
    uint16_t progress = sv_dashboard_motion_track_progress_q16(
        &page->focus_style_motion, now_ms);
    /* The focus style responds simultaneously with the selection box, without having to wait for the half-time timeline. */
    uint16_t typography_progress = sv_dashboard_motion_ease_q16(
        SV_DASHBOARD_MOTION_EASE_FOLLOW, progress);
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        page->row_focus_mix[index] = (uint16_t)sv_dashboard_motion_lerp(
            page->row_focus_mix_from[index],
            page->row_focus_mix_to[index],
            typography_progress);
    }
    if(progress == UINT16_MAX) {
        for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
            page->row_focus_mix[index] = page->row_focus_mix_to[index];
        }
        sv_dashboard_motion_track_set(&page->focus_style_motion, UINT16_MAX);
    }
}

static int find_row_for_task(
    const sv_dashboard_lvgl_mission_board_page_t *page,
    uint64_t task_id,
    const bool *used)
{
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        if(!used[index] && page->rows[index].task_id == task_id) {
            return index;
        }
    }
    return -1;
}

static int physical_row_for_task_id(
    const sv_dashboard_lvgl_mission_board_page_t *page,
    uint64_t task_id)
{
    if(task_id == 0U) return -1;
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        if(page->rows[index].task_id == task_id) return index;
    }
    return -1;
}

static void apply_selected_row_bump(
    sv_dashboard_lvgl_mission_board_page_t *page)
{
    if(page == NULL) return;
    int focused_row = physical_row_for_task_id(page, page->focus_task_id);
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        sv_dashboard_lvgl_task_row_present_horizontal_offset(
            &page->rows[index],
            index == focused_row ? page->selected_row_bump_x : 0);
    }
}

static uint16_t intro_progress(uint32_t elapsed_ms,
                               uint32_t delay_ms,
                               uint32_t duration_ms)
{
    if(elapsed_ms <= delay_ms) return 0U;
    uint32_t local_ms = elapsed_ms - delay_ms;
    if(local_ms >= duration_ms) return UINT16_MAX;
    return (uint16_t)(((uint64_t)local_ms * UINT16_MAX) / duration_ms);
}

static void settle_intro_visuals(
    sv_dashboard_lvgl_mission_board_page_t *page,
    bool consume_active)
{
    if(page == NULL) return;
    bool was_active = page->intro_active;
    page->intro_active = false;
    if(consume_active && was_active) {
        page->intro_completed = true;
        page->intro_pending = false;
    }
    page->intro_selection_visible = true;
    page->intro_selection_opa = LV_OPA_COVER;
    page->intro_visible_row_count = 0U;
    memset(page->intro_row_animated, 0, sizeof(page->intro_row_animated));
    present_header_intro(page, 0, LV_OPA_COVER);
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        sv_dashboard_lvgl_task_row_settle_intro(&page->rows[index]);
    }
}

static void begin_intro_if_ready(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms,
    uint8_t task_count,
    uint8_t window_start,
    bool motion_visible)
{
    if(page == NULL || !page->intro_pending || task_count == 0U ||
       !motion_visible) return;
    page->intro_pending = false;
    if(page->config.reduced_motion) {
        page->intro_completed = true;
        settle_intro_visuals(page, false);
        return;
    }
    page->intro_active = true;
    page->intro_completed = false;
    page->intro_started_ms = now_ms;
    page->intro_window_start = window_start;
    uint8_t remaining = task_count > window_start ?
        (uint8_t)(task_count - window_start) : 0U;
    page->intro_visible_row_count =
        remaining < SV_DASHBOARD_LVGL_VISIBLE_ROWS ?
            remaining : SV_DASHBOARD_LVGL_VISIBLE_ROWS;
    page->intro_selection_visible = false;
    page->intro_selection_opa = LV_OPA_TRANSP;
    present_header_intro(
        page, MISSION_INTRO_HEADER_FROM_X, LV_OPA_TRANSP);
}

static void step_intro(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms)
{
    if(page == NULL || !page->intro_active) return;
    int32_t signed_elapsed = (int32_t)(now_ms - page->intro_started_ms);
    uint32_t elapsed_ms = signed_elapsed < 0 ? 0U : (uint32_t)signed_elapsed;
    uint16_t header_progress = intro_progress(
        elapsed_ms, 0U, MISSION_INTRO_HEADER_MS);
    present_header_intro(
        page,
        sv_dashboard_motion_lerp(
            MISSION_INTRO_HEADER_FROM_X,
            0,
            sv_dashboard_motion_spring_q16(header_progress)),
        (lv_opa_t)sv_dashboard_motion_lerp(
            LV_OPA_TRANSP,
            LV_OPA_COVER,
            sv_dashboard_motion_ease_q16(
                SV_DASHBOARD_MOTION_EASE_OUT, header_progress)));

    memset(page->intro_row_animated, 0, sizeof(page->intro_row_animated));
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        sv_dashboard_lvgl_task_row_t *row = &page->rows[index];
        bool visible_slot = row->task_id != 0U &&
            row->slot_index >= page->intro_window_start &&
            row->slot_index < (uint8_t)(page->intro_window_start +
                                        page->intro_visible_row_count);
        if(!visible_slot) {
            sv_dashboard_lvgl_task_row_settle_intro(row);
            continue;
        }
        page->intro_row_animated[index] = true;
        uint8_t rank = (uint8_t)(row->slot_index - page->intro_window_start);
        uint32_t delay_ms = MISSION_INTRO_ROW_DELAY_MS +
            (uint32_t)rank * MISSION_INTRO_ROW_STAGGER_MS;
        uint16_t progress = intro_progress(
            elapsed_ms, delay_ms, MISSION_INTRO_ROW_MS);
        uint16_t spring = sv_dashboard_motion_spring_q16(progress);
        sv_dashboard_lvgl_task_row_present_intro(
            row,
            sv_dashboard_motion_lerp(
                MISSION_INTRO_ROW_FROM_Y, 0, spring),
            (lv_opa_t)sv_dashboard_motion_lerp(
                LV_OPA_TRANSP,
                LV_OPA_COVER,
                sv_dashboard_motion_ease_q16(
                    SV_DASHBOARD_MOTION_EASE_OUT, progress)),
            (uint16_t)sv_dashboard_motion_lerp(
                MISSION_INTRO_ROW_FROM_SCALE, LV_SCALE_NONE, spring));
    }

    uint32_t first_row_settle_ms = MISSION_INTRO_ROW_DELAY_MS +
        MISSION_INTRO_ROW_MS;
    uint16_t selection_progress = intro_progress(
        elapsed_ms, first_row_settle_ms, MISSION_INTRO_SELECTION_MS);
    page->intro_selection_visible = elapsed_ms >= first_row_settle_ms;
    page->intro_selection_opa = (lv_opa_t)sv_dashboard_motion_lerp(
        LV_OPA_TRANSP,
        LV_OPA_COVER,
        sv_dashboard_motion_ease_q16(
            SV_DASHBOARD_MOTION_EASE_OUT, selection_progress));

    uint32_t rows_end_ms = first_row_settle_ms;
    if(page->intro_visible_row_count > 0U) {
        rows_end_ms += (uint32_t)(page->intro_visible_row_count - 1U) *
            MISSION_INTRO_ROW_STAGGER_MS;
    }
    uint32_t intro_end_ms = rows_end_ms;
    if(intro_end_ms < MISSION_INTRO_HEADER_MS) {
        intro_end_ms = MISSION_INTRO_HEADER_MS;
    }
    if(intro_end_ms < first_row_settle_ms + MISSION_INTRO_SELECTION_MS) {
        intro_end_ms = first_row_settle_ms + MISSION_INTRO_SELECTION_MS;
    }
    if(elapsed_ms >= intro_end_ms) {
        page->intro_completed = true;
        settle_intro_visuals(page, false);
    }
}

static int find_free_row(
    const sv_dashboard_lvgl_mission_board_page_t *page,
    const bool *used)
{
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        if(!used[index] && page->rows[index].task_id == 0U) return index;
    }
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        if(!used[index]) return index;
    }
    return -1;
}

static int8_t projected_window_anchor_rows(
    const sv_dashboard_lvgl_mission_board_page_t *page,
    const uint8_t *old_slot_for_task,
    uint8_t count)
{
    if(page->task_count != count || count < 2U) return 0;

    int8_t anchor_rows = 0;
    uint8_t retained_count = 0U;
    for(uint8_t task_index = 0U; task_index < count; ++task_index) {
        if(old_slot_for_task[task_index] >= SLASHVIBE_APP_MAX_TASKS) continue;
        int32_t shift = (int32_t)old_slot_for_task[task_index] - task_index;
        if(shift == 0 || shift < INT8_MIN || shift > INT8_MAX) return 0;
        if(retained_count == 0U) {
            anchor_rows = (int8_t)shift;
        } else if(shift != anchor_rows) {
            return 0;
        }
        retained_count++;
    }

    uint8_t displaced_count = anchor_rows < 0 ?
        (uint8_t)(-anchor_rows) : (uint8_t)anchor_rows;
    return retained_count >= 2U &&
           retained_count + displaced_count == count ? anchor_rows : 0;
}

static uint8_t consume_scroll(
    const sv_dashboard_lvgl_mission_board_page_t *page,
    const sv_dashboard_render_state_t *state,
    uint8_t count,
    uint8_t fallback)
{
    if(state->scroll_intent_sequence == page->scroll_intent_sequence ||
       state->scroll_intent == SV_DASHBOARD_SCROLL_NONE ||
       count <= SV_DASHBOARD_LVGL_VISIBLE_ROWS) {
        return fallback;
    }
    int32_t maximum = count - SV_DASHBOARD_LVGL_VISIBLE_ROWS;
    int32_t window = page->window_start;
    switch(state->scroll_intent) {
    case SV_DASHBOARD_SCROLL_BY:
        window += state->scroll_delta >= 0 ?
            (state->scroll_delta + SV_DASHBOARD_LVGL_ROW_STEP / 2) /
                SV_DASHBOARD_LVGL_ROW_STEP :
            (state->scroll_delta - SV_DASHBOARD_LVGL_ROW_STEP / 2) /
                SV_DASHBOARD_LVGL_ROW_STEP;
        break;
    case SV_DASHBOARD_SCROLL_TOP: window = 0; break;
    case SV_DASHBOARD_SCROLL_BOTTOM: window = maximum; break;
    case SV_DASHBOARD_SCROLL_NONE:
    default: return fallback;
    }
    if(window < 0) window = 0;
    if(window > maximum) window = maximum;
    return (uint8_t)window;
}

static void render_providers(
    sv_dashboard_lvgl_mission_board_page_t *page,
    const sv_app_workspace_t *workspace,
    uint32_t now_ms)
{
    const uint8_t metric_count = sv_app_workspace_metric_count(workspace);
    for(uint8_t index = 0U; index < 2U; ++index) {
        const sv_app_metric_t *metric =
            sv_app_workspace_metric_at(workspace, index);
        const bool placeholder = metric_count == 0U && index == 0U;
        if(metric == NULL && !placeholder) {
            sv_dashboard_lvgl_provider_card_settle_feedback(
                &page->provider_cards[index]);
            set_hidden(page->provider_cards[index].container, true);
            continue;
        }
        set_hidden(page->provider_cards[index].container, false);
        sv_token_metric_presentation_t presentation;
        if(metric != NULL) sv_token_metric_present(metric, &presentation);
        else sv_token_metric_present_empty(&presentation);
        sv_dashboard_lvgl_provider_card_view_t view = {
            .provider = presentation.provider,
            .health = presentation.health,
            .token_id = metric != NULL ? metric->token_id : 0U,
            .name = presentation.name,
            .status = presentation.status,
            .value = presentation.value,
            .support_primary = presentation.support_primary,
            .support_secondary = presentation.support_secondary,
        };
        sv_dashboard_lvgl_provider_card_render_at(
            &page->provider_cards[index], &view, now_ms);
    }
}

static void render_token(
    sv_dashboard_lvgl_mission_board_page_t *page,
    bool expanded,
    uint32_t now_ms,
    bool animate)
{
    (void)expanded;
    expanded = false;
    int32_t target_y = SV_DASHBOARD_LVGL_LIST_Y -
        SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED;
    if(page->token_expanded != expanded) {
        start_token_transition(page, expanded, now_ms, animate);
        sv_dashboard_motion_track_retarget(
            &page->viewport_motion, lv_obj_get_y(page->viewport), target_y,
            now_ms, SV_DASHBOARD_MOTION_STATE_MS,
            SV_DASHBOARD_MOTION_EASE_OUT,
            page->config.reduced_motion || !animate);
    }
    for(uint8_t index = 0U; index < 2U; ++index) {
        sv_dashboard_lvgl_provider_card_set_expanded(
            &page->provider_cards[index], expanded, now_ms, animate);
        sv_dashboard_lvgl_provider_card_step_motion(
            &page->provider_cards[index], now_ms);
    }
    present_viewport_y(
        page, sv_dashboard_motion_track_sample(&page->viewport_motion, now_ms));
    sample_token_transition(page, now_ms);
}

bool sv_dashboard_lvgl_mission_board_page_create(
    sv_dashboard_lvgl_mission_board_page_t *page,
    lv_obj_t *parent,
    const sv_dashboard_lvgl_mission_board_page_config_t *config)
{
    if(page == NULL || parent == NULL || config == NULL) return false;
    memset(page, 0, sizeof(*page));
    page->config = *config;
    page->focus_index = UINT8_MAX;
    page->selection_source_row = UINT8_MAX;
    page->selection_target_row = UINT8_MAX;
    page->root = plain_object(parent);
    if(page->root == NULL) return false;
    style_root(page->root);
    page->header_presentation_opa = LV_OPA_COVER;
    page->selection_presentation_opa = LV_OPA_COVER;
    page->selection_presentation_visible = true;
    page->intro_selection_opa = LV_OPA_COVER;
    page->intro_selection_visible = true;
    page->intro_pending = config->intro_enabled;
    sv_dashboard_lvgl_provider_card_config_t provider_config = {
        .name = config->provider,
        .badge = config->provider_badge,
        .metric = config->provider_metric,
        .token_value = config->token_value,
        .token_value_medium = config->token_value_medium,
        .token_value_small = config->token_value_small,
        .meta = config->provider_support,
        .reduced_motion = config->reduced_motion,
    };
    for(uint8_t index = 0U; index < 2U; ++index) {
        if(!sv_dashboard_lvgl_provider_card_create(
               &page->provider_cards[index], page->root, index,
               &provider_config)) return false;
    }
    page->viewport = plain_object(page->root);
    if(page->viewport == NULL) return false;
    lv_obj_set_pos(page->viewport, 0,
                   SV_DASHBOARD_LVGL_LIST_Y -
                       SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED);
    page->viewport_presented_y = SV_DASHBOARD_LVGL_LIST_Y -
        SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED;
    page->viewport_presented_y_initialized = true;
    sv_dashboard_motion_track_set(&page->viewport_motion,
                                  SV_DASHBOARD_LVGL_LIST_Y -
                                      SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED);
    present_list_presentation(page, 0, LV_OPA_COVER);
    lv_obj_set_size(page->viewport, SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_LIST_H +
                        SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED);
    page->track = plain_object(page->viewport);
    if(page->track == NULL) return false;
    lv_obj_set_pos(page->track, 0,
                   SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED);
    page->track_presented_y = SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED;
    page->track_presented_y_initialized = true;
    lv_obj_add_flag(page->track, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    sv_dashboard_motion_track_set(
        &page->scroll_motion, SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED);
    sv_dashboard_motion_track_set(&page->focus_motion, 65535);
    sv_dashboard_motion_track_set(&page->focus_style_motion, 65535);
    sv_dashboard_motion_track_set(&page->selection_motion, 0);
    sv_dashboard_motion_track_set(&page->selection_color_motion, 65535);
    sv_dashboard_motion_track_set(&page->token_transition_motion, 65535);
    page->token_transition_phase_q16 = UINT16_MAX;
    page->token_transition_target_expanded = false;
    settle_selection_color(
        page, SV_DASHBOARD_LVGL_COLOR_MARKER_INACTIVE);
    settle_focus_presentation(page, -1);
    lv_obj_set_size(page->track, SV_DASHBOARD_LVGL_SCREEN_W,
                    SLASHVIBE_APP_MAX_TASKS * SV_DASHBOARD_LVGL_ROW_STEP);
    sv_dashboard_lvgl_task_row_config_t row_config = {
        .status = config->status,
        .title = config->title,
        .title_selected = config->title_selected,
        .breathing = config->breathing,
        .reduced_motion = config->reduced_motion,
    };
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        if(!sv_dashboard_lvgl_task_row_create(
               &page->rows[index], page->track, index, &row_config)) {
            return false;
        }
    }
    if(!sv_dashboard_lvgl_selection_glow_create(
           &page->selection_glow,
           page->root,
           SV_DASHBOARD_LVGL_ROW_X,
           SV_DASHBOARD_LVGL_LIST_Y,
           SV_DASHBOARD_LVGL_ROW_W,
           SV_DASHBOARD_LVGL_ROW_H,
           SV_DASHBOARD_LVGL_ROW_RADIUS)) {
        return false;
    }
    sv_dashboard_lvgl_selection_glow_configure_motion(
        &page->selection_glow,
        config->selection_glow,
        config->reduced_motion);
    page->selection_visual_opa = LV_OPA_TRANSP;
    page->empty_label = create_label(page->root, config->empty,
                                     SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY);
    if(page->empty_label == NULL) return false;
    lv_obj_set_style_text_align(page->empty_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(page->empty_label, 48, 220);
    lv_obj_set_size(page->empty_label, 704, 44);
    lv_obj_add_flag(page->empty_label, LV_OBJ_FLAG_HIDDEN);
    page->header_scrim = plain_object(page->root);
    if(page->header_scrim == NULL) return false;
    lv_obj_set_pos(page->header_scrim, 0, 0);
    lv_obj_set_size(page->header_scrim, SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_HEADER_H);
    lv_obj_set_style_bg_color(page->header_scrim,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_HEADER), 0);
    lv_obj_set_style_bg_opa(page->header_scrim, LV_OPA_COVER, 0);
    page->header_content = plain_object(page->root);
    if(page->header_content == NULL) return false;
    lv_obj_set_pos(page->header_content, 0, 0);
    lv_obj_set_size(page->header_content,
                    SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_HEADER_H);
    lv_obj_add_flag(page->header_content, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    for(uint8_t index = 0U; index < 2U; ++index) {
        lv_obj_set_parent(page->provider_cards[index].container,
                          page->header_content);
    }
    present_header_intro(page, 0, LV_OPA_COVER);
    page->bottom_scrim = plain_object(page->root);
    if(page->bottom_scrim == NULL) return false;
    lv_obj_set_pos(page->bottom_scrim, 0,
                   SV_DASHBOARD_LVGL_BOTTOM_SCRIM_Y);
    lv_obj_set_size(page->bottom_scrim, SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_BOTTOM_SCRIM_H);
    lv_obj_set_style_bg_color(page->bottom_scrim,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN), 0);
    lv_obj_set_style_bg_opa(page->bottom_scrim, LV_OPA_COVER, 0);
    return true;
}

static void step_page_motion_controllers(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms,
    bool motion_visible,
    uint8_t periodic_budget,
    uint8_t logical_budget,
    uint8_t animated_budget)
{
    if(!motion_visible) {
        settle_intro_visuals(page, true);
        page->periodic_controller_count = 0U;
        page->logical_controller_count = 0U;
        page->animated_node_count = 0U;
        for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
            sv_dashboard_lvgl_task_row_settle_position(&page->rows[index]);
            sv_dashboard_lvgl_task_row_suspend_motion_at(
                &page->rows[index], now_ms);
        }
        for(uint8_t index = 0U; index < 2U; ++index) {
            sv_dashboard_lvgl_provider_card_settle_feedback(
                &page->provider_cards[index]);
        }
        sv_dashboard_lvgl_selection_glow_step(
            &page->selection_glow, now_ms, false);
        int target_row = physical_row_for_task_id(page, page->focus_task_id);
        present_selection(
            page,
            target_row,
            false,
            page->selection_base_opa,
            now_ms);
        return;
    }

    bool navigation_active = page->scroll_motion.active ||
                             page->focus_motion.active ||
                             page->selection_motion.active ||
                             page->selection_color_motion.active;
    if(animated_budget > SV_DASHBOARD_MOTION_MAX_ANIMATED_NODES) {
        animated_budget = SV_DASHBOARD_MOTION_MAX_ANIMATED_NODES;
    }
    bool selection_animated = page->selection_motion.active ||
                              page->selection_color_motion.active;
    uint8_t navigation_nodes = (uint8_t)(
        page->scroll_motion.active + selection_animated);
    uint8_t animated_remaining = animated_budget > navigation_nodes ?
        (uint8_t)(animated_budget - navigation_nodes) : 0U;
    uint8_t intro_nodes = page->intro_active ?
        (uint8_t)(1U + page->intro_visible_row_count +
                  (page->intro_selection_visible ? 1U : 0U)) : 0U;
    if(intro_nodes > animated_remaining) {
        settle_intro_visuals(page, true);
        intro_nodes = 0U;
    } else {
        animated_remaining = (uint8_t)(animated_remaining - intro_nodes);
    }

    bool viewport_active = page->viewport_motion.active;
    bool provider_active[2];
    for(uint8_t index = 0U; index < 2U; ++index) {
        provider_active[index] =
            sv_dashboard_lvgl_provider_card_motion_active(
                &page->provider_cards[index]);
    }
    bool token_active = page->token_transition_active;
    if(page->intro_active) {
        if(viewport_active) {
            sv_dashboard_motion_track_set(
                &page->viewport_motion, page->viewport_motion.to);
            present_viewport_y(page, page->viewport_motion.to);
            viewport_active = false;
        }
        for(uint8_t index = 0U; index < 2U; ++index) {
            sv_dashboard_lvgl_provider_card_settle_motion(
                &page->provider_cards[index]);
            provider_active[index] = false;
        }
        if(token_active) {
            sv_dashboard_motion_track_set(
                &page->token_transition_motion,
                page->token_expanded ? 0 : UINT16_MAX);
            page->token_transition_phase_q16 =
                page->token_expanded ? 0U : UINT16_MAX;
            page->token_transition_target_expanded = page->token_expanded;
            page->token_transition_active = false;
            token_active = false;
        }
    }
    uint8_t content_nodes = (uint8_t)(
        token_active + viewport_active +
        provider_active[0] + provider_active[1]);
    if(content_nodes > animated_remaining) {
        if(viewport_active) {
            sv_dashboard_motion_track_set(&page->viewport_motion,
                                          page->viewport_motion.to);
            present_viewport_y(page, page->viewport_motion.to);
            viewport_active = false;
        }
        for(uint8_t index = 0U; index < 2U; ++index) {
            sv_dashboard_lvgl_provider_card_settle_motion(
                &page->provider_cards[index]);
            provider_active[index] = false;
        }
        if(token_active) {
            sv_dashboard_motion_track_set(
                &page->token_transition_motion,
                page->token_expanded ? 0 : UINT16_MAX);
            page->token_transition_phase_q16 =
                page->token_expanded ? 0U : UINT16_MAX;
            page->token_transition_target_expanded = page->token_expanded;
            page->token_transition_active = false;
            token_active = false;
        }
        content_nodes = 0U;
    } else {
        animated_remaining = (uint8_t)(
            animated_remaining - content_nodes);
    }
    bool content_active = token_active || viewport_active ||
                          provider_active[0] || provider_active[1];
    uint8_t reorder_nodes = 0U;
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        reorder_nodes = (uint8_t)(reorder_nodes +
            sv_dashboard_lvgl_task_row_position_motion_active(
                &page->rows[index]));
    }
    bool reorder_active = reorder_nodes > 0U;
    bool list_content_active = false;
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        list_content_active = list_content_active ||
            sv_dashboard_lvgl_text_roll_active(
                &page->rows[index].status_roll);
    }
    if(reorder_nodes > animated_remaining) {
        for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
            sv_dashboard_lvgl_task_row_settle_position(&page->rows[index]);
        }
        reorder_nodes = 0U;
        reorder_active = false;
    } else {
        animated_remaining = (uint8_t)(animated_remaining - reorder_nodes);
    }
    uint8_t one_shot_controller_count = (uint8_t)(
        navigation_active + content_active + reorder_active +
        page->intro_active);
    bool feedback_preempted = page->config.reduced_motion ||
        !page->numeric_feedback_enabled || navigation_active ||
        content_active || reorder_active || list_content_active ||
        page->intro_active;
    if(feedback_preempted) {
        for(uint8_t index = 0U; index < 2U; ++index) {
            sv_dashboard_lvgl_provider_card_settle_feedback(
                &page->provider_cards[index]);
        }
    } else {
        for(uint8_t index = 0U; index < 2U; ++index) {
            sv_dashboard_lvgl_provider_card_step_feedback(
                &page->provider_cards[index], now_ms);
        }
        bool feedback_active = false;
        for(uint8_t index = 0U; index < 2U; ++index) {
            feedback_active = feedback_active ||
                sv_dashboard_lvgl_provider_card_feedback_active(
                    &page->provider_cards[index]);
        }
        if(!feedback_active &&
           logical_budget > one_shot_controller_count &&
           animated_remaining >= 2U) {
            for(uint8_t index = 0U; index < 2U && !feedback_active; ++index) {
                const sv_dashboard_lvgl_provider_feedback_kind_t kinds[] = {
                    SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_PRIMARY,
                    SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_SECONDARY,
                    SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_HEALTH,
                };
                for(uint8_t kind_index = 0U;
                    kind_index < sizeof(kinds) / sizeof(kinds[0]) &&
                        !feedback_active;
                    ++kind_index) {
                    feedback_active =
                        sv_dashboard_lvgl_provider_card_start_feedback(
                            &page->provider_cards[index], kinds[kind_index],
                            now_ms, animated_remaining);
                    if(feedback_active &&
                       kinds[kind_index] !=
                           SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_HEALTH) {
                        sv_dashboard_lvgl_numeric_roll_t *roll =
                            kinds[kind_index] ==
                                SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_SECONDARY ?
                            &page->provider_cards[index].secondary_roll :
                            &page->provider_cards[index].primary_roll;
                        page->numeric_feedback_generation++;
                        roll->generation = page->numeric_feedback_generation;
                        page->numeric_feedback_token_id = roll->token_id;
                        page->numeric_feedback_value_role =
                            (uint8_t)roll->value_role;
                    }
                }
            }
        }
        uint8_t feedback_nodes = 0U;
        for(uint8_t index = 0U; index < 2U; ++index) {
            feedback_nodes = (uint8_t)(feedback_nodes +
                sv_dashboard_lvgl_provider_card_feedback_animated_nodes(
                    &page->provider_cards[index]));
        }
        if(feedback_nodes > animated_remaining) {
            for(uint8_t index = 0U; index < 2U; ++index) {
                sv_dashboard_lvgl_provider_card_settle_feedback(
                    &page->provider_cards[index]);
            }
        } else if(feedback_nodes > 0U) {
            animated_remaining = (uint8_t)(animated_remaining -
                                            feedback_nodes);
            one_shot_controller_count++;
            reorder_nodes = (uint8_t)(reorder_nodes + feedback_nodes);
        }
    }
    page->animated_node_count = (uint8_t)(
        navigation_nodes + intro_nodes + content_nodes + reorder_nodes);
    page->periodic_controller_count = 0U;
    uint8_t remaining = periodic_budget >
                            SV_DASHBOARD_MOTION_MAX_PERIODIC_CONTROLLERS ?
        SV_DASHBOARD_MOTION_MAX_PERIODIC_CONTROLLERS : periodic_budget;
    if(logical_budget > SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS) {
        logical_budget = SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS;
    }
    uint8_t periodic_capacity = logical_budget > one_shot_controller_count ?
        (uint8_t)(logical_budget - one_shot_controller_count) : 0U;
    if(remaining > periodic_capacity) remaining = periodic_capacity;
    uint8_t periodic_node_capacity = animated_budget >
                                         page->animated_node_count ?
        (uint8_t)(animated_budget - page->animated_node_count) : 0U;
    if(remaining > periodic_node_capacity) remaining = periodic_node_capacity;
    bool marker_enabled[SLASHVIBE_APP_MAX_TASKS] = {false};
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        marker_enabled[index] = remaining > 0U &&
            !page->intro_active &&
            sv_dashboard_lvgl_task_row_marker_motion_active(&page->rows[index]);
        if(marker_enabled[index]) {
            remaining--;
            page->periodic_controller_count++;
        }
    }
    bool rapid_input = (uint32_t)(now_ms - page->last_focus_change_ms) <
        SV_DASHBOARD_MOTION_INPUT_COALESCE_MS;
    bool selected_glow_enabled = remaining > 0U &&
        !page->intro_active &&
        !rapid_input &&
        sv_dashboard_lvgl_selection_glow_is_active(&page->selection_glow);
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        sv_dashboard_lvgl_task_row_step_motion(
            &page->rows[index], now_ms, marker_enabled[index]);
    }
    sv_dashboard_lvgl_selection_glow_step(
        &page->selection_glow, now_ms, selected_glow_enabled);
    page->periodic_controller_count = (uint8_t)(
        page->periodic_controller_count + (selected_glow_enabled ? 1U : 0U));
    page->animated_node_count = (uint8_t)(page->animated_node_count +
                                          page->periodic_controller_count);
    page->logical_controller_count = (uint8_t)(
        one_shot_controller_count + page->periodic_controller_count);
}

void sv_dashboard_lvgl_mission_board_page_render(
    sv_dashboard_lvgl_mission_board_page_t *page,
    const sv_dashboard_render_state_t *state,
    uint32_t now_ms,
    bool motion_visible,
    uint8_t periodic_budget,
    uint8_t logical_budget,
    uint8_t animated_budget)
{
    if(page == NULL || state == NULL || page->root == NULL) return;
    sample_row_positions(page, now_ms);
    int32_t previous_track_y = presented_motion_y(
        &page->scroll_motion, page->track);
    int32_t previous_selection_screen_y =
        presented_motion_y(&page->viewport_motion, page->viewport) +
            previous_track_y +
            page->selection_visual_y;
    bool previous_selection_visible = page->focus_task_id != 0U &&
        !page->token_expanded;
    uint8_t count = sv_app_workspace_count(&state->workspace);
    page->numeric_feedback_enabled =
        state->workspace.connection != SV_APP_CONNECTION_DISCONNECTED;
    uint8_t focus = state->focus_index < count ? state->focus_index : UINT8_MAX;
    int direction = 0;
    if(focus != UINT8_MAX) {
        const sv_host_task_t *target = sv_app_workspace_task_at(&state->workspace, focus);
        if(target != NULL && target->task_id != page->focus_task_id) {
            /* Locate the previous identity in the new cache: numeric indices
             * can stay unchanged when its eight-task window shifts. */
            for(uint8_t index = 0U; index < count; ++index) {
                const sv_host_task_t *previous = sv_app_workspace_task_at(&state->workspace, index);
                if(previous != NULL && previous->task_id == page->focus_task_id) {
                    direction = focus > index ? 1 : -1;
                    break;
                }
            }
        }
    }
    uint8_t next_window = target_window_start(focus, count, page->window_start, direction);
    next_window = consume_scroll(page, state, count, next_window);
    begin_intro_if_ready(page, now_ms, count, next_window, motion_visible);
    bool standard_motion_visible = motion_visible;
    int32_t next_track_y = SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED -
        (int32_t)next_window * SV_DASHBOARD_LVGL_ROW_STEP;
    bool token_changed = state->token_expanded != page->token_expanded;
    render_providers(page, &state->workspace, now_ms);
    render_token(
        page, state->token_expanded, now_ms, standard_motion_visible);
    int row_for_task[SLASHVIBE_APP_MAX_TASKS];
    uint8_t old_slot_for_task[SLASHVIBE_APP_MAX_TASKS];
    bool used[SLASHVIBE_APP_MAX_TASKS] = {0};
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        row_for_task[index] = -1;
        old_slot_for_task[index] = UINT8_MAX;
    }
    for(uint8_t task_index = 0U; task_index < count; ++task_index) {
        const sv_host_task_t *task =
            sv_app_workspace_task_at(&state->workspace, task_index);
        if(task == NULL) continue;
        int row_index = find_row_for_task(page, task->task_id, used);
        if(row_index >= 0) {
            row_for_task[task_index] = row_index;
            old_slot_for_task[task_index] =
                page->rows[row_index].slot_index;
            used[row_index] = true;
        }
    }
    for(uint8_t task_index = 0U; task_index < count; ++task_index) {
        if(row_for_task[task_index] >= 0) continue;
        int row_index = find_free_row(page, used);
        if(row_index < 0) continue;
        row_for_task[task_index] = row_index;
        used[row_index] = true;
    }
    int8_t projection_anchor_rows = token_changed ? 0 :
        projected_window_anchor_rows(page, old_slot_for_task, count);
    bool same_task_set = page->task_count == count && count > 1U;
    bool task_order_changed = false;
    for(uint8_t task_index = 0U; task_index < count; ++task_index) {
        if(old_slot_for_task[task_index] >= SLASHVIBE_APP_MAX_TASKS) {
            same_task_set = false;
            break;
        }
        task_order_changed = task_order_changed ||
            old_slot_for_task[task_index] != task_index;
    }
    bool animate_reorder = same_task_set && task_order_changed &&
        projection_anchor_rows == 0 && !token_changed &&
        standard_motion_visible &&
        !page->config.reduced_motion;
    for(uint8_t task_index = 0U; task_index < count; ++task_index) {
        int row_index = row_for_task[task_index];
        if(row_index >= 0) {
            sv_dashboard_lvgl_task_row_retarget_slot(
                &page->rows[row_index], task_index, now_ms,
                animate_reorder);
        }
    }
    bool projection_motion_active = projection_anchor_rows != 0 &&
        standard_motion_visible && !page->config.reduced_motion;
    int32_t navigation_track_y = previous_track_y;
    if(projection_motion_active) {
        navigation_track_y = previous_track_y +
            (int32_t)projection_anchor_rows * SV_DASHBOARD_LVGL_ROW_STEP;
        sv_dashboard_motion_track_set(
            &page->scroll_motion, navigation_track_y);
        present_track_y(page, navigation_track_y);
    }

    int previous_row = physical_row_for_task_id(page, page->focus_task_id);
    int target_row = focus < count ? row_for_task[focus] : -1;
    const sv_host_task_t *target_task = focus < count ?
        sv_app_workspace_task_at(&state->workspace, focus) : NULL;
    uint64_t target_task_id = target_task != NULL ? target_task->task_id : 0U;
    bool focused_row_reordering = valid_row_index(target_row) &&
        sv_dashboard_lvgl_task_row_position_motion_active(
            &page->rows[target_row]);
    bool focus_changed = focus != page->focus_index ||
                         target_task_id != page->focus_task_id;
    bool first_focus = page->focus_index == UINT8_MAX &&
                       page->focus_task_id == 0U;
    if(focus_changed) {
        page->last_focus_change_ms = first_focus ?
            now_ms - SV_DASHBOARD_LVGL_SELECTION_HALO_SETTLE_MS : now_ms;
        sv_dashboard_motion_track_retarget(
            &page->focus_motion,
            0,
            65535,
            now_ms,
            SV_DASHBOARD_MOTION_SELECTION_TRANSFER_MS,
            SV_DASHBOARD_MOTION_EASE_STANDARD,
            page->config.reduced_motion || !standard_motion_visible);
    }
    if(token_changed || !standard_motion_visible ||
       page->config.reduced_motion) {
        settle_focus_presentation(
            page,
            state->token_expanded && !page->token_transition_active ?
                -1 : target_row);
    }

    uint32_t target_color_rgb = target_task != NULL ?
        sv_dashboard_lvgl_task_marker_color_rgb(target_task->state) :
        SV_DASHBOARD_LVGL_COLOR_MARKER_INACTIVE;
    if(target_color_rgb != page->selection_color_to_rgb ||
       !standard_motion_visible || page->config.reduced_motion ||
       state->token_expanded) {
        retarget_selection_color(
            page,
            target_color_rgb,
            now_ms,
            !first_focus && standard_motion_visible &&
                !page->config.reduced_motion &&
                !state->token_expanded);
    }
    sample_selection_color(page, now_ms);

    bool transfer_source_valid = !page->token_transition_active &&
        page->selection_transfer_active &&
        page->selection_source_row < SLASHVIBE_APP_MAX_TASKS &&
        used[page->selection_source_row] &&
        page->selection_source_task_id ==
            page->rows[page->selection_source_row].task_id;
    bool transfer_valid = transfer_source_valid &&
        valid_row_index(target_row) &&
        page->selection_target_row == target_row && target_task != NULL &&
        page->selection_target_task_id == target_task->task_id;
    int32_t selection_y = transfer_source_valid ?
        sv_dashboard_motion_track_sample(&page->selection_motion, now_ms) : 0;
    bool can_animate_focus = focus_changed && standard_motion_visible &&
        !page->config.reduced_motion && !state->token_expanded &&
        valid_row_index(previous_row) && valid_row_index(target_row) &&
        !focused_row_reordering;
    if(focus_changed) {
        if(can_animate_focus) {
            retarget_focus_presentation(page, target_row, now_ms);
        } else {
            settle_focus_presentation(
                page, state->token_expanded ? -1 : target_row);
        }
    }
    /* When reaching the edge of the window, the previous round of scrolling may not have ended yet; the new focus continues from the current
     * The screen positions should be continuous, to avoid reverse jumping caused by the difference in progress between the old scroll and the new checkbox. */
    bool focus_window_motion_active = can_animate_focus &&
        (next_window != page->window_start || page->scroll_motion.active);
    if(focus_window_motion_active) {
        page->selection_screen_anchor_y = previous_selection_screen_y;
        page->selection_screen_anchor_active = true;
    } else if(focus_changed) {
        page->selection_screen_anchor_active = false;
    }
    if(can_animate_focus) {
        int source_row = transfer_source_valid ?
            page->selection_source_row : previous_row;
        int32_t current_y;
        /* New targets always continue from the position of the already displayed selection box, without sampling future frames of the old animation in advance. */
        if(previous_selection_visible) {
            current_y = previous_selection_screen_y -
                presented_motion_y(&page->viewport_motion, page->viewport) -
                    navigation_track_y;
        } else {
            current_y = transfer_source_valid ? selection_y :
                row_selection_y(&page->rows[source_row]);
        }
        page->selection_source_row = (uint8_t)source_row;
        page->selection_target_row = (uint8_t)target_row;
        page->selection_source_task_id = page->rows[source_row].task_id;
        page->selection_target_task_id = target_task != NULL ?
            target_task->task_id : 0U;
        if(projection_motion_active) {
            sv_dashboard_motion_track_set(&page->selection_motion, current_y);
        }
        sv_dashboard_motion_track_retarget(
            &page->selection_motion,
            current_y,
            row_selection_y(&page->rows[target_row]),
            now_ms,
            SV_DASHBOARD_MOTION_SELECTION_TRANSFER_MS,
            SV_DASHBOARD_MOTION_EASE_FOLLOW,
            false);
        page->selection_transfer_active = page->selection_motion.active;
        selection_y = current_y;
    } else if(focus_changed || !standard_motion_visible ||
              page->config.reduced_motion || state->token_expanded ||
              (page->selection_transfer_active && !transfer_valid)) {
        settle_selection_transfer(page, target_row);
    }
    if(focused_row_reordering) {
        /* The selected task is moving as part of the reorder. Keep the
         * outline attached to its presented row instead of running a second
         * independent transfer track against its old slot. */
        settle_selection_transfer(page, target_row);
        page->selection_visual_y = row_selection_y(&page->rows[target_row]);
    }
    if(!page->token_transition_active && page->selection_transfer_active) {
        selection_y = sv_dashboard_motion_track_sample(
            &page->selection_motion, now_ms);
        if(!page->selection_motion.active) {
            settle_selection_transfer(page, target_row);
        }
    }
    sample_focus_presentation(page, now_ms);
    page->selection_visual_y = valid_row_index(target_row) ?
        row_selection_y(&page->rows[target_row]) : 0;
    if(!page->token_transition_active && page->selection_transfer_active) {
        page->selection_visual_y = selection_y;
    }
    for(uint8_t task_index = 0U; task_index < count; ++task_index) {
        int row_index = row_for_task[task_index];
        const sv_host_task_t *task =
            sv_app_workspace_task_at(&state->workspace, task_index);
        if(row_index < 0 || task == NULL) continue;
        sv_dashboard_lvgl_task_row_t *row = &page->rows[row_index];
        bool focused = task_index == focus;
        bool selected = focused && !state->token_expanded;
        sv_dashboard_lvgl_task_row_view_t view = {
            .task_id = task->task_id,
            .state = task->state,
            .selected = selected,
            /* A state promotion commonly reorders the same task. Keep the
             * per-character status transition attached to that retained row
             * instead of committing the new word before its move begins. */
            .animate_status = true,
            .focus_mix_q16 = token_focus_mix(
                page, page->row_focus_mix[row_index], focused),
            .title = task->title,
            .status = status_label(task->state),
        };
        sv_dashboard_lvgl_task_row_render(row, &view, now_ms);
    }
    for(uint8_t row_index = 0U;
        row_index < SLASHVIBE_APP_MAX_TASKS;
        ++row_index) {
        if(!used[row_index]) {
            page->row_focus_mix_from[row_index] = 0U;
            page->row_focus_mix_to[row_index] = 0U;
            page->row_focus_mix[row_index] = 0U;
            sv_dashboard_lvgl_task_row_hide(&page->rows[row_index]);
        }
    }
    if(count == 0U) {
        set_hidden(page->empty_label, false);
        set_cached_label(page->empty_label, page->empty_text,
                         sizeof(page->empty_text),
                         state->workspace.connection == SV_APP_CONNECTION_DISCONNECTED ?
                             "Waiting for Mac Host" : "No active AI sessions");
    } else {
        set_hidden(page->empty_label, true);
    }
    if(page->scroll_motion.to != next_track_y) {
        bool coupled_navigation = projection_motion_active ||
                                  focus_window_motion_active;
        sv_dashboard_motion_track_retarget(
            &page->scroll_motion, navigation_track_y, next_track_y,
            now_ms,
            coupled_navigation ?
                SV_DASHBOARD_MOTION_SELECTION_TRANSFER_MS :
                SV_DASHBOARD_MOTION_SCROLL_MS,
            SV_DASHBOARD_MOTION_EASE_FOLLOW,
            page->config.reduced_motion || !standard_motion_visible);
    }
    page->scroll_progress_q16 = sv_dashboard_motion_track_progress_q16(
        &page->scroll_motion, now_ms);
    (void)sv_dashboard_motion_track_sample(&page->focus_motion, now_ms);
    page->focus_progress_q16 = sv_dashboard_motion_track_progress_q16(
        &page->focus_motion, now_ms);
    present_track_y(
        page, sv_dashboard_motion_track_sample(&page->scroll_motion, now_ms));
    if(page->selection_screen_anchor_active) {
        page->selection_visual_y = anchored_selection_screen_y(
            page, target_row, now_ms) -
            presented_motion_y(&page->viewport_motion, page->viewport) -
            presented_motion_y(&page->scroll_motion, page->track);
    }
    step_intro(page, now_ms);
    present_selection(
        page,
        target_row,
        page->selection_transfer_active,
        token_selection_opa(page, target_task != NULL),
        now_ms);
    page->focus_index = focus;
    page->focus_task_id = target_task_id;
    apply_selected_row_bump(page);
    page->window_start = next_window;
    page->task_count = count;
    page->scroll_intent_sequence = state->scroll_intent_sequence;

    step_page_motion_controllers(page, now_ms, motion_visible,
                                 periodic_budget, logical_budget,
                                 animated_budget);
}

void sv_dashboard_lvgl_mission_board_page_tick_motion(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms,
    bool motion_visible,
    uint8_t periodic_budget,
    uint8_t logical_budget,
    uint8_t animated_budget)
{
    if(page == NULL || page->root == NULL) return;
    sample_row_positions(page, now_ms);

    for(uint8_t index = 0U; index < 2U; ++index) {
        if(sv_dashboard_lvgl_provider_card_motion_active(
               &page->provider_cards[index])) {
            sv_dashboard_lvgl_provider_card_step_motion(
                &page->provider_cards[index], now_ms);
        }
    }
    if(page->viewport_motion.active) {
        present_viewport_y(
            page,
            sv_dashboard_motion_track_sample(&page->viewport_motion, now_ms));
    }

    sample_token_transition(page, now_ms);
    sample_selection_color(page, now_ms);
    sample_focus_presentation(page, now_ms);
    int target_row = physical_row_for_task_id(page, page->focus_task_id);
    int32_t selection_y = valid_row_index(target_row) ?
        row_selection_y(&page->rows[target_row]) : 0;
    bool focused_row_reordering = valid_row_index(target_row) &&
        sv_dashboard_lvgl_task_row_position_motion_active(
            &page->rows[target_row]);
    if(focused_row_reordering) {
        page->selection_transfer_active = false;
        selection_y = row_selection_y(&page->rows[target_row]);
    } else if(!page->token_transition_active && page->selection_transfer_active) {
        selection_y = sv_dashboard_motion_track_sample(
            &page->selection_motion, now_ms);
        if(!page->selection_motion.active) {
            settle_selection_transfer(page, target_row);
            selection_y = valid_row_index(target_row) ?
                row_selection_y(&page->rows[target_row]) : 0;
        }
    }
    page->selection_visual_y = selection_y;
    for(uint8_t row_index = 0U;
        row_index < SLASHVIBE_APP_MAX_TASKS;
        ++row_index) {
        sv_dashboard_lvgl_task_row_t *row = &page->rows[row_index];
        if(row->task_id == 0U) continue;
        bool focused = row->task_id != 0U &&
            row->task_id == page->focus_task_id;
        sv_dashboard_lvgl_task_row_view_t view = {
            .task_id = row->task_id,
            .state = row->state,
            .selected = row->selected,
            /* Motion ticks refresh focus styling on the retained row. They
             * must not turn an in-flight status roll into an immediate
             * commit; task-row render treats animate_status=false as an
             * explicit request to settle the transition. */
            .animate_status = true,
            .focus_mix_q16 = token_focus_mix(
                page, page->row_focus_mix[row_index], focused),
            .title = row->title_text,
            .status = row->status_text,
        };
        sv_dashboard_lvgl_task_row_render(row, &view, now_ms);
    }

    page->scroll_progress_q16 = sv_dashboard_motion_track_progress_q16(
        &page->scroll_motion, now_ms);
    /* focus_motion is the logical focus transaction clock. Progress queries
     * are observational and do not settle a completed track; sample it once
     * per tick so a single navigation cannot reserve a controller forever. */
    (void)sv_dashboard_motion_track_sample(&page->focus_motion, now_ms);
    page->focus_progress_q16 = sv_dashboard_motion_track_progress_q16(
        &page->focus_motion, now_ms);
    if(page->scroll_motion.active) {
        present_track_y(
            page,
            sv_dashboard_motion_track_sample(&page->scroll_motion, now_ms));
    }
    if(page->selection_screen_anchor_active) {
        if(page->selection_transfer_active || page->scroll_motion.active) {
            page->selection_visual_y = anchored_selection_screen_y(
                page, target_row, now_ms) -
                presented_motion_y(&page->viewport_motion, page->viewport) -
                presented_motion_y(&page->scroll_motion, page->track);
        } else {
            page->selection_screen_anchor_active = false;
            page->selection_visual_y = valid_row_index(target_row) ?
                row_selection_y(&page->rows[target_row]) : 0;
        }
    }
    step_intro(page, now_ms);
    apply_selected_row_bump(page);
    present_selection(
        page,
        target_row,
        page->selection_transfer_active,
        token_selection_opa(page, target_row >= 0),
        now_ms);
    step_page_motion_controllers(page, now_ms, motion_visible,
                                 periodic_budget, logical_budget,
                                 animated_budget);
}

void sv_dashboard_lvgl_mission_board_page_settle_motion(
    sv_dashboard_lvgl_mission_board_page_t *page,
    uint32_t now_ms)
{
    if(page == NULL || page->root == NULL) return;

    settle_intro_visuals(page, true);

    sv_dashboard_motion_track_set(&page->scroll_motion,
                                  page->scroll_motion.to);
    sv_dashboard_motion_track_set(&page->viewport_motion,
                                  page->viewport_motion.to);
    sv_dashboard_motion_track_set(&page->focus_motion,
                                  page->focus_motion.to);
    present_track_y(page, page->scroll_motion.to);
    present_viewport_y(page, page->viewport_motion.to);
    page->scroll_progress_q16 = UINT16_MAX;
    page->focus_progress_q16 = UINT16_MAX;
    page->selection_screen_anchor_active = false;

    int target_row = physical_row_for_task_id(page, page->focus_task_id);
    settle_selection_transfer(page, target_row);
    page->selection_visual_y = valid_row_index(target_row) ?
        row_selection_y(&page->rows[target_row]) : 0;
    settle_focus_presentation(
        page, page->token_expanded ? -1 : target_row);
    settle_selection_color(page, page->selection_color_to_rgb);
    sv_dashboard_motion_track_set(
        &page->token_transition_motion,
        page->token_expanded ? 0 : UINT16_MAX);
    page->token_transition_phase_q16 =
        page->token_expanded ? 0U : UINT16_MAX;
    page->token_transition_target_expanded = page->token_expanded;
    page->token_transition_active = false;
    present_selection(
        page,
        target_row,
        false,
        page->token_expanded ? LV_OPA_TRANSP : LV_OPA_COVER,
        now_ms);

    for(uint8_t index = 0U; index < 2U; ++index) {
        sv_dashboard_lvgl_provider_card_settle_motion(
            &page->provider_cards[index]);
        sv_dashboard_lvgl_provider_card_settle_feedback(
            &page->provider_cards[index]);
    }
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        sv_dashboard_lvgl_task_row_settle_position(&page->rows[index]);
        sv_dashboard_lvgl_task_row_suspend_motion_at(
            &page->rows[index], now_ms);
    }
    page->periodic_controller_count = 0U;
    page->logical_controller_count = 0U;
    page->animated_node_count = 0U;
}

void sv_dashboard_lvgl_mission_board_page_set_visible(
    sv_dashboard_lvgl_mission_board_page_t *page,
    bool visible)
{
    if(page == NULL || page->root == NULL) return;
    if(!visible) {
        sv_dashboard_lvgl_mission_board_page_stop_animations(page);
        for(uint8_t index = 0U; index < 2U; ++index) {
            sv_dashboard_lvgl_provider_card_settle_feedback(
                &page->provider_cards[index]);
        }
    }
    set_hidden(page->root, !visible);
}

static void reset_intro_lifecycle(
    sv_dashboard_lvgl_mission_board_page_t *page)
{
    if(page == NULL) return;
    settle_intro_visuals(page, false);
    page->intro_started_ms = 0U;
    page->intro_pending = page->config.intro_enabled;
    page->intro_active = false;
    page->intro_completed = false;
}

void sv_dashboard_lvgl_mission_board_page_reset(
    sv_dashboard_lvgl_mission_board_page_t *page)
{
    if(page == NULL || page->root == NULL) return;
    sv_dashboard_lvgl_mission_board_page_stop_animations(page);
    sv_dashboard_motion_track_set(
        &page->scroll_motion, SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED);
    present_track_y(page, SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED);
    sv_dashboard_motion_track_set(
        &page->viewport_motion,
        SV_DASHBOARD_LVGL_LIST_Y - SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED);
    present_viewport_y(
        page,
        SV_DASHBOARD_LVGL_LIST_Y - SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED);
    page->window_start = 0U;
    page->focus_index = UINT8_MAX;
    page->focus_task_id = 0U;
    page->task_count = 0U;
    page->scroll_intent_sequence = 0U;
    page->last_focus_change_ms = 0U;
    page->scroll_progress_q16 = UINT16_MAX;
    page->focus_progress_q16 = UINT16_MAX;
    settle_selection_transfer(page, -1);
    settle_focus_presentation(page, -1);
    page->selection_visual_y = 0;
    page->selection_screen_anchor_active = false;
    sv_dashboard_lvgl_mission_board_page_settle_transition(page, true);
    reset_intro_lifecycle(page);
    present_selection(page, -1, false, LV_OPA_TRANSP, 0U);
}

void sv_dashboard_lvgl_mission_board_page_present_transition(
    sv_dashboard_lvgl_mission_board_page_t *page,
    int32_t selected_row_x,
    int32_t list_x,
    lv_opa_t list_opa,
    lv_opa_t header_opa,
    lv_opa_t selection_opa)
{
    if(page == NULL || page->root == NULL) return;
    if(selected_row_x < 0) selected_row_x = 0;
    if(selected_row_x > MISSION_SELECTED_ROW_BUMP_MAX_PX) {
        selected_row_x = MISSION_SELECTED_ROW_BUMP_MAX_PX;
    }
    page->selected_row_bump_x = selected_row_x;
    page->header_presentation_opa = header_opa;
    page->selection_presentation_opa = selection_opa;
    page->selection_presentation_visible = selection_opa > LV_OPA_TRANSP;
    present_list_presentation(page, list_x, list_opa);
    present_header_intro(
        page, page->intro_header_x, page->intro_header_opa);
    apply_selected_row_bump(page);
    int target_row = physical_row_for_task_id(page, page->focus_task_id);
    present_selection(
        page,
        target_row,
        page->selection_transfer_active,
        page->selection_base_opa,
        0U);
}

void sv_dashboard_lvgl_mission_board_page_settle_transition(
    sv_dashboard_lvgl_mission_board_page_t *page,
    bool list_visible)
{
    sv_dashboard_lvgl_mission_board_page_present_transition(
        page,
        0,
        0,
        list_visible ? LV_OPA_COVER : LV_OPA_TRANSP,
        list_visible ? LV_OPA_COVER : LV_OPA_TRANSP,
        list_visible ? LV_OPA_COVER : LV_OPA_TRANSP);
}

int32_t sv_dashboard_lvgl_mission_board_page_scroll_y(
    const sv_dashboard_lvgl_mission_board_page_t *page)
{
    if(page == NULL || page->track == NULL) return 0;
    int32_t y = lv_obj_get_y(page->track) -
        SV_DASHBOARD_LVGL_LIST_TOP_GLOW_BLEED;
    return y < 0 ? -y : 0;
}

lv_obj_t *sv_dashboard_lvgl_mission_board_page_root(
    sv_dashboard_lvgl_mission_board_page_t *page)
{
    return page != NULL ? page->root : NULL;
}

bool sv_dashboard_lvgl_mission_board_page_inspect(
    const sv_dashboard_lvgl_mission_board_page_t *page,
    sv_dashboard_lvgl_mission_board_inspection_t *out_inspection)
{
    if(page == NULL || page->root == NULL || out_inspection == NULL) {
        return false;
    }
    memset(out_inspection, 0, sizeof(*out_inspection));
    out_inspection->focus_index = page->focus_index;
    out_inspection->window_start = page->window_start;
    out_inspection->task_count = page->task_count;
    out_inspection->token_expanded = page->token_expanded;
    out_inspection->scroll_y =
        sv_dashboard_lvgl_mission_board_page_scroll_y(page);
    out_inspection->viewport_y = lv_obj_get_y(page->viewport);
    out_inspection->track_y = lv_obj_get_y(page->track);
    out_inspection->provider_width =
        sv_dashboard_lvgl_provider_card_width(&page->provider_cards[0]);
    out_inspection->provider_height =
        sv_dashboard_lvgl_provider_card_height(&page->provider_cards[0]);
    out_inspection->focus_progress_q16 = page->focus_progress_q16;
    out_inspection->scroll_progress_q16 = page->scroll_progress_q16;
    out_inspection->periodic_controller_count =
        page->periodic_controller_count;
    out_inspection->logical_controller_count = page->logical_controller_count;
    out_inspection->animated_node_count = page->animated_node_count;
    out_inspection->selection_transfer_active =
        page->selection_transfer_active;
    out_inspection->token_transition_active =
        page->token_transition_active;
    out_inspection->token_transition_target_expanded =
        page->token_transition_target_expanded;
    out_inspection->token_transition_generation =
        page->token_transition_generation;
    out_inspection->token_transition_phase_q16 =
        page->token_transition_phase_q16;
    out_inspection->numeric_roll_token_id =
        page->numeric_feedback_token_id;
    out_inspection->numeric_roll_generation =
        page->numeric_feedback_generation;
    out_inspection->numeric_roll_value_role =
        page->numeric_feedback_value_role;
    for(uint8_t index = 0U; index < 2U; ++index) {
        const sv_dashboard_lvgl_provider_card_t *card =
            &page->provider_cards[index];
        const sv_dashboard_lvgl_numeric_roll_t *roll =
            sv_dashboard_lvgl_provider_card_active_feedback(
                card);
        if(roll != NULL) {
            out_inspection->numeric_roll_active = true;
            out_inspection->numeric_roll_changed_slot_count =
                roll->changed_slot_count;
            out_inspection->numeric_roll_glyph_node_count =
                (uint8_t)(roll->changed_slot_count * 2U);
            out_inspection->numeric_roll_phase_q16 = roll->phase_q16;
            break;
        }
        if(card->health_color_active) {
            out_inspection->provider_health_color_active = true;
            out_inspection->provider_health_color_token_id = card->token_id;
            out_inspection->provider_health_color_generation =
                card->health_color_generation;
            out_inspection->provider_health_color_phase_q16 =
                card->health_color_phase_q16;
            out_inspection->provider_health_color_from_rgb =
                card->health_color_from_rgb;
            out_inspection->provider_health_color_to_rgb =
                card->health_color_to_rgb;
            out_inspection->provider_health_color_rgb =
                card->health_color_rgb;
            break;
        }
    }
    out_inspection->selection_color_rgb = page->selection_color_rgb;
    out_inspection->intro_active = page->intro_active;
    out_inspection->intro_completed = page->intro_completed;
    out_inspection->intro_visible_row_count = page->intro_visible_row_count;
    out_inspection->intro_header_x = page->intro_header_x;
    out_inspection->list_translate_x = page->presented_list_translate_x;
    out_inspection->selected_row_bump_x = page->selected_row_bump_x;
    out_inspection->header_content_opacity = page->presented_header_opa;
    out_inspection->list_opacity = page->presented_list_opa;
    out_inspection->selection_opacity = page->selection_visual_opa;
    out_inspection->selection_visible =
        page->selection_glow.selected &&
        page->selection_glow.root != NULL &&
        !lv_obj_has_flag(page->selection_glow.root, LV_OBJ_FLAG_HIDDEN) &&
        page->selection_visual_opa > LV_OPA_TRANSP;
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        uint8_t slot = page->rows[index].slot_index;
        if(page->rows[index].task_id == 0U ||
           slot >= SLASHVIBE_APP_MAX_TASKS) {
            continue;
        }
        lv_obj_t *marker = page->rows[index].marker.root;
        if(marker != NULL) {
            lv_area_t area;
            lv_obj_get_coords(marker, &area);
            out_inspection->row_marker_x[slot] = area.x1;
            out_inspection->row_marker_y[slot] = area.y1;
            out_inspection->row_marker_width[slot] = lv_obj_get_width(marker);
            out_inspection->row_marker_height[slot] = lv_obj_get_height(marker);
        }
        out_inspection->row_task_id[slot] = page->rows[index].task_id;
        out_inspection->row_focus_mix_q16[slot] =
            page->row_focus_mix[index];
        out_inspection->row_intro_y[slot] = page->rows[index].intro_y;
        out_inspection->row_intro_opa[slot] = page->rows[index].intro_opa;
        out_inspection->row_intro_scale[slot] =
            page->rows[index].intro_scale;
    }
    if(page->selection_glow.selected &&
       page->selection_glow.root != NULL) {
        lv_area_t selection_area;
        lv_obj_get_coords(page->selection_glow.root, &selection_area);
        out_inspection->selection_x = selection_area.x1;
        out_inspection->selection_y = selection_area.y1;
        out_inspection->selection_width =
            lv_obj_get_width(page->selection_glow.root);
        out_inspection->selection_height =
            lv_obj_get_height(page->selection_glow.root);
    }
    return true;
}

void sv_dashboard_lvgl_mission_board_page_stop_animations(
    sv_dashboard_lvgl_mission_board_page_t *page)
{
    if(page == NULL) return;
    settle_intro_visuals(page, true);
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        sv_dashboard_lvgl_task_row_settle_position(&page->rows[index]);
        sv_dashboard_lvgl_task_row_suspend_motion(&page->rows[index]);
    }
    for(uint8_t index = 0U; index < 2U; ++index) {
        sv_dashboard_lvgl_provider_card_t *card = &page->provider_cards[index];
        if(card->container == NULL) continue;
        sv_dashboard_lvgl_provider_card_settle_feedback(card);
        sv_dashboard_motion_track_set(&card->x_motion,
                                      lv_obj_get_x(card->container));
        sv_dashboard_motion_track_set(&card->y_motion,
                                      lv_obj_get_y(card->container));
        sv_dashboard_motion_track_set(&card->width_motion,
                                      lv_obj_get_width(card->container));
        sv_dashboard_motion_track_set(&card->height_motion,
                                      lv_obj_get_height(card->container));
    }
    if(page->track != NULL) {
        sv_dashboard_motion_track_set(&page->scroll_motion,
                                      lv_obj_get_y(page->track));
        page->track_presented_y = lv_obj_get_y(page->track);
        page->track_presented_y_initialized = true;
    }
    if(page->viewport != NULL) {
        sv_dashboard_motion_track_set(&page->viewport_motion,
                                      lv_obj_get_y(page->viewport));
        page->viewport_presented_y = lv_obj_get_y(page->viewport);
        page->viewport_presented_y_initialized = true;
    }
    int focused_row = physical_row_for_task_id(page, page->focus_task_id);
    settle_selection_transfer(page, focused_row);
    sv_dashboard_lvgl_selection_glow_set_transfer_active(
        &page->selection_glow, false);
    sv_dashboard_lvgl_selection_glow_step(
        &page->selection_glow, 0U, false);
    settle_selection_color(page, page->selection_color_to_rgb);
    sv_dashboard_motion_track_set(
        &page->token_transition_motion,
        page->token_expanded ? 0 : UINT16_MAX);
    page->token_transition_phase_q16 = page->token_expanded ? 0 : UINT16_MAX;
    page->token_transition_target_expanded = page->token_expanded;
    page->token_transition_active = false;
    settle_focus_presentation(page, focused_row);
    sv_dashboard_motion_track_set(&page->focus_motion, 65535);
    page->periodic_controller_count = 0U;
    page->logical_controller_count = 0U;
    page->animated_node_count = 0U;
}

void sv_dashboard_lvgl_mission_board_page_deinit(
    sv_dashboard_lvgl_mission_board_page_t *page)
{
    if(page == NULL) return;
    sv_dashboard_lvgl_mission_board_page_stop_animations(page);
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        sv_dashboard_lvgl_task_row_deinit(&page->rows[index]);
    }
    for(uint8_t index = 0U; index < 2U; ++index) {
        sv_dashboard_lvgl_provider_card_deinit(&page->provider_cards[index]);
    }
    if(page->root != NULL) lv_obj_delete(page->root);
    memset(page, 0, sizeof(*page));
}
