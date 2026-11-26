#include "slashvibe_dashboard_lvgl_detail_page.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "slashvibe_dashboard_lvgl_detail_assets.h"
#include "slashvibe_dashboard_lvgl_detail_presentation.h"
#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"
#include "detail/slashvibe_dashboard_lvgl_detail_surfaces.h"

static const char s_detail_waiting_hint[] =
    "Turn to pick · Press to confirm";

enum {
    DETAIL_CONTENT_LEAD_MS = 90,
    DETAIL_CONTENT_FADE_OUT_MS = 150,
    DETAIL_CONTENT_FADE_IN_MS = 200,
};

static void swap_pending_content(sv_dashboard_lvgl_detail_page_t *page,
                                 uint32_t now_ms);
static void layout_detail_document(
    sv_dashboard_lvgl_detail_page_t *page,
    bool detail_voice_visible);
static void bind_waiting_content_identity(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task);
static void settle_waiting_content_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    uint32_t now_ms);
static void sync_waiting_selection(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task,
    const sv_detail_interaction_t *interaction,
    uint32_t now_ms,
    bool animate);

static lv_obj_t *transition_body_root(
    const sv_dashboard_lvgl_detail_page_t *page,
    sv_dashboard_lvgl_detail_transition_body_t body)
{
    if(page == NULL) return NULL;
    switch(body) {
    case SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_PRIMARY:
        return page->main_content;
    case SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_HISTORY:
        return page->history_content;
    case SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_VOICE:
        return page->voice.root;
    case SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_COUNT:
    default:
        return NULL;
    }
}

static uint16_t transition_element_progress(uint32_t elapsed_ms,
                                            uint32_t delay_ms)
{
    if(elapsed_ms > SV_DASHBOARD_LVGL_DETAIL_TRANSITION_TOTAL_MS) {
        elapsed_ms = SV_DASHBOARD_LVGL_DETAIL_TRANSITION_TOTAL_MS;
    }
    if(elapsed_ms <= delay_ms) return 0U;
    uint32_t local_ms = elapsed_ms - delay_ms;
    if(local_ms >= SV_DASHBOARD_MOTION_PAGE_CONTENT_MS) {
        return UINT16_MAX;
    }
    uint16_t linear = (uint16_t)(
        ((uint64_t)local_ms * UINT16_MAX) /
        SV_DASHBOARD_MOTION_PAGE_CONTENT_MS);
    return sv_dashboard_motion_ease_q16(
        SV_DASHBOARD_MOTION_EASE_OUT, linear);
}

static void present_transition_root(lv_obj_t *root,
                                    uint16_t progress_q16,
                                    int32_t *out_translate_x,
                                    lv_opa_t *out_opa)
{
    int32_t translate_x = sv_dashboard_motion_lerp(
        SV_DASHBOARD_LVGL_DETAIL_TRANSITION_TRANSLATE_PX,
        0,
        progress_q16);
    lv_opa_t opacity = (lv_opa_t)sv_dashboard_motion_lerp(
        LV_OPA_TRANSP,
        LV_OPA_COVER,
        progress_q16);
    if(root != NULL) {
        if(lv_obj_get_style_translate_x(root, LV_PART_MAIN) != translate_x) {
            lv_obj_set_style_translate_x(root, translate_x, 0);
        }
        if(lv_obj_get_style_opa(root, LV_PART_MAIN) != opacity) {
            lv_obj_set_style_opa(root, opacity, 0);
        }
    }
    if(out_translate_x != NULL) *out_translate_x = translate_x;
    if(out_opa != NULL) *out_opa = opacity;
}

static void step_content_transition(sv_dashboard_lvgl_detail_page_t *page,
                                    uint32_t now_ms)
{
    if(page == NULL || page->main_content_transition == NULL ||
       page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_STABLE) return;
    uint32_t elapsed = now_ms >= page->content_transition_started_ms ?
        now_ms - page->content_transition_started_ms : 0U;
    lv_opa_t opacity = LV_OPA_TRANSP;
    if(page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_LEAD) {
        if(elapsed < DETAIL_CONTENT_LEAD_MS ||
           sv_dashboard_lvgl_text_roll_active(
               &page->working_section_header.title_roll)) return;
        page->content_phase = SV_DASHBOARD_DETAIL_CONTENT_FADE_OUT;
        page->content_transition_started_ms = now_ms;
        elapsed = 0U;
    }
    if(page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_FADE_OUT) {
        opacity = elapsed >= DETAIL_CONTENT_FADE_OUT_MS ? LV_OPA_COVER :
            (lv_opa_t)(((uint32_t)LV_OPA_COVER * elapsed) /
                       DETAIL_CONTENT_FADE_OUT_MS);
        if(elapsed >= DETAIL_CONTENT_FADE_OUT_MS) {
            swap_pending_content(page, now_ms);
            page->content_phase = SV_DASHBOARD_DETAIL_CONTENT_FADE_IN;
            page->content_transition_started_ms = now_ms;
            elapsed = 0U;
            opacity = LV_OPA_COVER;
        }
    }
    if(page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_FADE_IN) {
        opacity = elapsed >= DETAIL_CONTENT_FADE_IN_MS ? LV_OPA_TRANSP :
            (lv_opa_t)(LV_OPA_COVER -
                ((uint32_t)LV_OPA_COVER * elapsed) /
                 DETAIL_CONTENT_FADE_IN_MS);
        if(elapsed >= DETAIL_CONTENT_FADE_IN_MS) {
            page->content_phase = SV_DASHBOARD_DETAIL_CONTENT_STABLE;
            opacity = LV_OPA_TRANSP;
        }
    }
    lv_obj_set_style_bg_opa(page->main_content_transition, opacity, 0);
    if(opacity == LV_OPA_TRANSP) {
        lv_obj_add_flag(page->main_content_transition, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(page->main_content_transition, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(page->main_content_transition);
    }
}

static void keep_content_transition_on_top(
    sv_dashboard_lvgl_detail_page_t *page)
{
    if(page != NULL && page->main_content_transition != NULL &&
       page->content_phase != SV_DASHBOARD_DETAIL_CONTENT_STABLE) {
        lv_obj_move_foreground(page->main_content_transition);
    }
}

static void cancel_content_transition(
    sv_dashboard_lvgl_detail_page_t *page)
{
    if(page == NULL) return;
    page->content_phase = SV_DASHBOARD_DETAIL_CONTENT_STABLE;
    page->content_transition_started_ms = 0U;
    page->content_transition_swapped = false;
    page->pending_content_valid = false;
    page->pending_detail_voice_visible = false;
    if(page->main_content_transition != NULL) {
        lv_obj_set_style_bg_opa(page->main_content_transition, LV_OPA_TRANSP, 0);
        lv_obj_add_flag(page->main_content_transition, LV_OBJ_FLAG_HIDDEN);
    }
}

static void cache_pending_content(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task,
    const sv_dashboard_render_state_t *state)
{
    if(page == NULL || task == NULL) return;
    page->pending_content_task = *task;
    page->pending_content_valid = true;
    page->content_target_sequence = task->sequence;
    page->pending_detail_interaction = state != NULL ?
        state->detail_interaction : (sv_detail_interaction_t){0};
    page->pending_detail_voice_visible = state != NULL &&
                                         state->detail_voice_visible;
    if(task->working_history != NULL) {
        page->pending_working_history = *task->working_history;
        if(page->pending_working_history.count >
           SLASHVIBE_WORKING_MESSAGE_COUNT_MAX) {
            page->pending_working_history.count =
                SLASHVIBE_WORKING_MESSAGE_COUNT_MAX;
        }
        page->pending_content_task.working_history =
            &page->pending_working_history;
    } else {
        page->pending_content_task.working_history = NULL;
    }
    page->pending_content_task.prompt_history = NULL;
    if(task->working_items != NULL) {
        page->pending_working_items = *task->working_items;
        if(page->pending_working_items.count >
           SLASHVIBE_WORKING_ITEM_COUNT_MAX) {
            page->pending_working_items.count =
                SLASHVIBE_WORKING_ITEM_COUNT_MAX;
        }
        page->pending_content_task.working_items =
            &page->pending_working_items;
    } else {
        page->pending_content_task.working_items = NULL;
    }
    page->pending_content_task.voice_transcript = NULL;
}

static void swap_pending_content(sv_dashboard_lvgl_detail_page_t *page,
                                 uint32_t now_ms)
{
    if(page == NULL || !page->pending_content_valid) return;
    sv_dashboard_lvgl_detail_main_render(
        page, &page->pending_content_task, &page->pending_detail_interaction);
    sync_waiting_selection(page,
                           &page->pending_content_task,
                           &page->pending_detail_interaction,
                           now_ms,
                           false);
    layout_detail_document(page, page->pending_detail_voice_visible);
    bind_waiting_content_identity(page, &page->pending_content_task);
    page->state = page->pending_content_task.state;
    page->pending_content_valid = false;
    page->content_transition_swapped = true;
}

static void settle_content_transition(sv_dashboard_lvgl_detail_page_t *page,
                                      uint32_t now_ms)
{
    if(page == NULL ||
       page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_STABLE) {
        return;
    }
    if(page->pending_content_valid) swap_pending_content(page, now_ms);
    cancel_content_transition(page);
}

/* Detail owns its complete retained subtree.  These helpers intentionally do
 * not escape this page module so the facade cannot mutate child geometry. */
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

static void set_hidden(lv_obj_t *object, bool hidden)
{
    if(object == NULL) return;
    if(hidden) lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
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

static const char *detail_status_label(sv_host_task_state_t state)
{
    return state == SV_HOST_TASK_RUN ? "Working" : status_label(state);
}

static lv_color_t status_color(sv_host_task_state_t state)
{
    switch(state) {
    case SV_HOST_TASK_RUN:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WORKING);
    case SV_HOST_TASK_CHECK:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_DONE);
    case SV_HOST_TASK_INPUT:
    case SV_HOST_TASK_APPROVE:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WAITING);
    case SV_HOST_TASK_ERROR:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ERROR);
    case SV_HOST_TASK_IDLE:
    case SV_HOST_TASK_UNKNOWN:
    default:
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_IDLE);
    }
}

static lv_color_t marker_color(sv_host_task_state_t state)
{
    return lv_color_hex(sv_dashboard_lvgl_task_marker_color_rgb(state));
}

static void style_root(lv_obj_t *root)
{
    lv_obj_set_size(root, SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_SCREEN_H);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN),
                              0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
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

bool sv_dashboard_lvgl_detail_page_create(
    sv_dashboard_lvgl_detail_page_t *page,
    lv_obj_t *parent,
    const sv_dashboard_lvgl_detail_page_config_t *config)
{
    if(page == NULL || parent == NULL || config == NULL) return false;
    memset(page, 0, sizeof(*page));
    page->config = *config;
    page->root = plain_object(parent);
    if(page->root == NULL) return false;
    style_root(page->root);

    page->header_root = plain_object(page->root);
    if(page->header_root == NULL) return false;
    lv_obj_set_size(page->header_root, SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_DETAIL_HEADER_H);
    lv_obj_set_style_bg_color(page->header_root,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ROW), 0);
    lv_obj_set_style_bg_opa(page->header_root, LV_OPA_COVER, 0);
    if(!sv_dashboard_lvgl_status_glow_create_centered(
           &page->header_marker, page->header_root,
           SV_DASHBOARD_LVGL_DETAIL_MARKER_CENTER_X,
           SV_DASHBOARD_LVGL_DETAIL_MARKER_CENTER_Y)) return false;

    const lv_font_t *header_font = font_or_default(config->header);
    const int32_t header_line_height = lv_font_get_line_height(header_font);
    if(!sv_dashboard_lvgl_text_roll_create(
           &page->header_title_roll,
           page->header_root,
           header_font,
           SV_DASHBOARD_LVGL_DETAIL_HEADER_TITLE_W,
           header_line_height)) return false;
    page->header_title = page->header_title_roll.root;
    lv_obj_set_pos(page->header_title,
                   SV_DASHBOARD_LVGL_DETAIL_HEADER_TITLE_X,
                   sv_dashboard_lvgl_header_center_y(header_line_height));

    const sv_dashboard_lvgl_detail_section_header_config_t fixed_header_config = {
        .title_font = config->status,
        .meta_font = config->meta,
        .reduced_motion = config->reduced_motion,
    };
    if(!sv_dashboard_lvgl_detail_section_header_create(
           &page->fixed_section_header,
           page->root,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_X,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_Y +
               SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_Y,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_W,
           &fixed_header_config)) return false;

    lv_obj_t *rule = plain_object(page->root);
    page->section_rule = plain_object(page->root);
    if(rule == NULL || page->section_rule == NULL) return false;
    lv_obj_set_pos(rule, 0, SV_DASHBOARD_LVGL_HEADER_H - 1);
    lv_obj_set_size(rule, SV_DASHBOARD_LVGL_SCREEN_W, 1);
    lv_obj_set_style_bg_color(rule,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT_TERTIARY), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_50, 0);
    lv_obj_set_pos(page->section_rule, 0,
                   SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_Y - 1);
    lv_obj_set_size(page->section_rule, SV_DASHBOARD_LVGL_SCREEN_W, 1);
    lv_obj_set_style_bg_color(page->section_rule,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT_TERTIARY), 0);
    lv_obj_set_style_bg_opa(page->section_rule, LV_OPA_30, 0);

    page->viewport = plain_object(page->root);
    if(page->viewport == NULL) return false;
    lv_obj_set_pos(page->viewport, 0, SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_Y);
    lv_obj_set_size(page->viewport, SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_H);
    lv_obj_set_style_clip_corner(page->viewport, true, 0);
    page->track = plain_object(page->viewport);
    if(page->track == NULL) return false;
    lv_obj_set_pos(page->track, 0, 0);
    lv_obj_set_size(page->track, SV_DASHBOARD_LVGL_DETAIL_CONTENT_W,
                    SV_DASHBOARD_LVGL_DETAIL_TRACK_H);
    page->main_content = plain_object(page->track);
    page->history_content = plain_object(page->track);
    page->context_content = plain_object(page->track);
    if(page->main_content == NULL || page->history_content == NULL ||
       page->context_content == NULL) return false;
    page->main_content_transition = plain_object(page->main_content);
    if(page->main_content_transition == NULL) return false;
    lv_obj_set_pos(page->main_content_transition, 0,
                   SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y);
    lv_obj_set_size(page->main_content_transition,
                    SV_DASHBOARD_LVGL_DETAIL_CONTENT_W,
                    SV_DASHBOARD_LVGL_DETAIL_TRACK_H -
                        SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y);
    lv_obj_set_style_bg_color(page->main_content_transition,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN), 0);
    lv_obj_set_style_bg_opa(page->main_content_transition, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(page->main_content_transition, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(page->main_content, SV_DASHBOARD_LVGL_DETAIL_CONTENT_W,
                    SV_DASHBOARD_LVGL_DETAIL_TRACK_H);
    lv_obj_set_size(page->history_content, SV_DASHBOARD_LVGL_DETAIL_CONTENT_W,
                    SV_DASHBOARD_LVGL_DETAIL_TRACK_H);
    lv_obj_set_size(page->context_content, SV_DASHBOARD_LVGL_DETAIL_CONTENT_W,
                    SV_DASHBOARD_LVGL_DETAIL_TRACK_H);
    /* The non-working primary header is a document section, never a fixed
     * subtitle. Reparent it into the retained primary subtree once that
     * subtree exists. */
    if(page->fixed_section_header.root != NULL) {
        lv_obj_set_parent(page->fixed_section_header.root, page->main_content);
        lv_obj_set_pos(page->fixed_section_header.root,
                       SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_X,
                       SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_Y);
    }

    const sv_dashboard_lvgl_detail_section_header_config_t working_header_config = {
        .title_font = config->status,
        .meta_font = config->meta,
        .with_activity = true,
        .reduced_motion = config->reduced_motion,
    };
    if(!sv_dashboard_lvgl_detail_section_header_create(
           &page->working_section_header,
           page->main_content,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_X,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_Y,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_W,
           &working_header_config)) return false;
    const sv_dashboard_lvgl_detail_section_header_config_t history_header_config = {
        .title_font = config->status,
        .meta_font = config->history_meta,
        .reduced_motion = config->reduced_motion,
    };
    if(!sv_dashboard_lvgl_detail_section_header_create(
           &page->history_section_header,
           page->history_content,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_X,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_Y,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_W,
           &history_header_config)) return false;
    if(!sv_dashboard_lvgl_detail_section_header_create(
           &page->context_section_header,
           page->context_content,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_X,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_Y,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_W,
           &fixed_header_config)) return false;

    if(!sv_dashboard_lvgl_step_list_create(
           &page->main_steps, page->main_content, config->step, 32, 16,
           SV_DASHBOARD_LVGL_DETAIL_INNER_W, 47, 6U)) return false;
    page->content_divider = plain_object(page->main_content);
    page->current_marker = plain_object(page->main_content);
    page->current_spinner = sv_lvgl_create(
        page->main_content, SV_LVGL_CREATE_ARC);
    page->current_step = create_label(page->main_content, config->current_step,
                                      SV_DASHBOARD_LVGL_COLOR_WORKING);
    page->body = create_label(page->main_content, config->output,
                              SV_DASHBOARD_LVGL_COLOR_TEXT);
    if(page->content_divider == NULL || page->current_marker == NULL ||
       page->current_spinner == NULL || page->current_step == NULL ||
       page->body == NULL) return false;
    lv_obj_set_pos(page->content_divider, SV_DASHBOARD_LVGL_DETAIL_INNER_X, 194);
    lv_obj_set_size(page->content_divider, SV_DASHBOARD_LVGL_DETAIL_INNER_W, 1);
    lv_obj_set_style_bg_color(page->content_divider,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT_TERTIARY), 0);
    lv_obj_set_style_bg_opa(page->content_divider, LV_OPA_40, 0);
    lv_obj_set_pos(page->current_marker, SV_DASHBOARD_LVGL_DETAIL_INNER_X, 216);
    lv_obj_set_size(page->current_marker, 24, 24);
    lv_obj_set_style_radius(page->current_marker, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(page->current_marker, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(page->current_marker, 2, 0);
    lv_obj_set_style_border_color(page->current_marker,
                                  lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WORKING), 0);
    lv_obj_set_style_shadow_width(page->current_marker, 10, 0);
    lv_obj_set_style_shadow_color(page->current_marker,
                                  lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WORKING), 0);
    lv_obj_set_style_shadow_opa(page->current_marker, LV_OPA_50, 0);
    lv_obj_remove_style_all(page->current_spinner);
    lv_obj_set_pos(page->current_spinner, SV_DASHBOARD_LVGL_DETAIL_INNER_X, 216);
    lv_obj_set_size(page->current_spinner, 24, 24);
    lv_obj_set_style_arc_width(page->current_spinner, 2, LV_PART_MAIN);
    lv_obj_set_style_arc_color(
        page->current_spinner, lv_color_hex(0xD9D9D9), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(page->current_spinner, LV_OPA_30, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(page->current_spinner, true, LV_PART_MAIN);
    lv_obj_set_style_arc_width(page->current_spinner, 2, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(
        page->current_spinner,
        lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WORKING),
        LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(
        page->current_spinner, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(
        page->current_spinner, true, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(page->current_spinner, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_arc_set_bg_angles(page->current_spinner, 0, 360);
    lv_arc_set_angles(page->current_spinner, 0, 270);
    lv_arc_set_rotation(page->current_spinner, 180);
    lv_obj_remove_flag(page->current_spinner, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(page->current_spinner, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_long_mode(page->current_step, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(page->current_step, 70, 211);
    lv_obj_set_size(page->current_step, 682, 40);
    lv_label_set_long_mode(page->body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(page->body, 8, 0);
    lv_obj_set_pos(page->body, SV_DASHBOARD_LVGL_DETAIL_INNER_X, 264);
    lv_obj_set_size(page->body, SV_DASHBOARD_LVGL_DETAIL_INNER_W, 200);

    page->context = create_label(page->context_content, config->body,
                                 SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY);
    if(page->context == NULL) return false;
    lv_label_set_long_mode(page->context, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(page->context, 8, 0);
    lv_obj_set_pos(page->context,
                   SV_DASHBOARD_LVGL_DETAIL_INNER_X,
                   SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y);
    lv_obj_set_size(page->context, SV_DASHBOARD_LVGL_DETAIL_INNER_W, 650);
    if(!sv_dashboard_lvgl_timeline_create(
           &page->history_timeline, page->history_content,
           config->history_meta, config->history_body,
           SV_DASHBOARD_LVGL_DETAIL_INNER_X - 12,
           SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y,
           SV_DASHBOARD_LVGL_DETAIL_INNER_W + 12, 52,
           SLASHVIBE_WORKING_MESSAGE_COUNT_MAX, true)) return false;
    page->history_empty = create_label(page->history_content, config->history_body,
                                       SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY);
    if(page->history_empty == NULL) return false;
    lv_obj_set_pos(page->history_empty,
                   SV_DASHBOARD_LVGL_DETAIL_INNER_X,
                   SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y);
    lv_obj_set_size(page->history_empty, SV_DASHBOARD_LVGL_DETAIL_INNER_W, 80);
    if(!sv_dashboard_lvgl_voice_panel_create(
           &page->voice, page->track, config->status, config->body,
           SV_DASHBOARD_LVGL_DETAIL_CONTENT_W)) return false;

    page->waiting_content = plain_object(page->main_content);
    if(page->waiting_content == NULL) return false;
    lv_obj_set_pos(page->waiting_content, 0, 0);
    lv_obj_set_size(page->waiting_content,
                    SV_DASHBOARD_LVGL_DETAIL_CONTENT_W,
                    SV_DASHBOARD_LVGL_DETAIL_TRACK_H);
    lv_obj_set_style_opa(page->waiting_content, LV_OPA_COVER, 0);
    page->waiting_question = create_label(page->waiting_content, config->body,
                                          SV_DASHBOARD_LVGL_COLOR_TEXT);
    if(page->waiting_question == NULL) return false;
    lv_label_set_long_mode(page->waiting_question, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(page->waiting_question, 48, 410);
    lv_obj_set_size(page->waiting_question, 704, 72);
    lv_obj_add_flag(page->waiting_question, LV_OBJ_FLAG_HIDDEN);
    for(uint8_t index = 0U;
        index < SV_HOST_MAX_WAITING_ROWS; ++index) {
        page->waiting_option_container[index] = plain_object(page->waiting_content);
        if(page->waiting_option_container[index] == NULL) return false;
        page->waiting_option_key[index] = create_label(
            page->waiting_option_container[index], config->current_step,
            SV_DASHBOARD_LVGL_COLOR_WAITING);
        page->waiting_option[index] = create_label(
            page->waiting_option_container[index], config->body,
            SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY);
        if(page->waiting_option_container[index] == NULL ||
           page->waiting_option_key[index] == NULL ||
           page->waiting_option[index] == NULL) return false;
        lv_obj_set_pos(page->waiting_option_container[index], 30,
                       500 + index * 90);
        lv_obj_set_size(page->waiting_option_container[index], 740, 78);
        lv_obj_set_style_radius(page->waiting_option_container[index], 12, 0);
        lv_obj_set_style_bg_color(page->waiting_option_container[index],
                                  lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ROW), 0);
        lv_obj_set_style_bg_opa(page->waiting_option_container[index],
                                LV_OPA_COVER, 0);
        char key[2] = {(char)('A' + index), '\0'};
        lv_label_set_text(page->waiting_option_key[index], key);
        lv_obj_set_pos(page->waiting_option_key[index], 20, 23);
        lv_obj_set_size(page->waiting_option_key[index], 24, 36);
        /* The line wrapping mode is statically configured; repeated settings will trigger notifications for LVGL text resizing and invalidation. */
        lv_label_set_long_mode(page->waiting_option[index],
            config->staggered_page_motion ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
        lv_obj_set_pos(page->waiting_option[index], 56, 20);
        lv_obj_set_size(page->waiting_option[index], 654, 42);
        if(!sv_dashboard_lvgl_selection_glow_create(
               &page->waiting_option_glow[index], page->waiting_content,
               30, 500 + index * 90, 740, 78, 12)) return false;
        sv_dashboard_lvgl_selection_glow_set_color(
            &page->waiting_option_glow[index],
            lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WAITING));
        lv_obj_add_flag(page->waiting_option_container[index], LV_OBJ_FLAG_HIDDEN);
    }
    sv_dashboard_lvgl_step_list_set_hidden(&page->main_steps, true);
    sv_dashboard_lvgl_timeline_set_hidden(&page->history_timeline, true);
    sv_dashboard_lvgl_detail_section_header_set_hidden(
        &page->working_section_header, true);
    sv_dashboard_lvgl_detail_section_header_set_hidden(
        &page->history_section_header, true);
    sv_dashboard_lvgl_detail_section_header_set_hidden(
        &page->context_section_header, true);
    sv_dashboard_lvgl_voice_panel_set_hidden(&page->voice, true);
    lv_obj_add_flag(page->main_content, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(page->history_content, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(page->context_content, LV_OBJ_FLAG_HIDDEN);
    if(!sv_dashboard_lvgl_scrollbar_create(
           &page->scrollbar, page->root, SV_DASHBOARD_LVGL_DETAIL_SCROLLBAR_X,
           SV_DASHBOARD_LVGL_DETAIL_SCROLLBAR_Y,
           SV_DASHBOARD_LVGL_DETAIL_SCROLLBAR_H)) return false;
    page->handoff_overlay = create_label(page->root, config->title,
                                         SV_DASHBOARD_LVGL_COLOR_SELECTION);
    if(page->handoff_overlay == NULL) return false;
    lv_label_set_text(page->handoff_overlay, "OPENING ON MAC");
    lv_obj_set_style_text_align(page->handoff_overlay, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_size(page->handoff_overlay, 420, 52);
    lv_obj_center(page->handoff_overlay);
    lv_obj_add_flag(page->handoff_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(page->root, LV_OBJ_FLAG_HIDDEN);
    sv_dashboard_lvgl_status_glow_configure_breathing(
        &page->header_marker, config->breathing, 0U, config->reduced_motion);
    page->viewport_height = SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_H;
    sv_dashboard_motion_track_set(&page->scroll_motion, 0);
    for(uint8_t index = 0U;
        index < SV_HOST_MAX_WAITING_ROWS; ++index) {
        sv_dashboard_lvgl_selection_glow_configure_motion(
            &page->waiting_option_glow[index], config->selection_glow,
            config->reduced_motion);
    }
    page->waiting_selected_option_index = UINT8_MAX;
    sv_dashboard_motion_track_set(&page->waiting_selection_motion, 0);
    page->waiting_selection_progress_q16 = UINT16_MAX;
    page->waiting_content_phase = SV_DASHBOARD_WAITING_CONTENT_STABLE;
    page->waiting_content_opa = LV_OPA_COVER;
    sv_dashboard_lvgl_detail_page_settle_transition(page, true);
    return true;
}

static bool waiting_selection_target(
    const sv_host_task_t *task,
    const sv_detail_interaction_t *interaction,
    uint8_t *out_index,
    uint64_t *out_option_id)
{
    if(task == NULL || interaction == NULL || out_index == NULL ||
       out_option_id == NULL || !task->waiting.has_waiting ||
       (task->state != SV_HOST_TASK_INPUT &&
        task->state != SV_HOST_TASK_APPROVE) ||
       interaction->waiting_focus != SV_DETAIL_WAITING_OPTIONS ||
       interaction->selected_option_index >= task->waiting.option_count ||
       interaction->selected_option_index >=
           SV_HOST_MAX_WAITING_ROWS) {
        return false;
    }
    *out_index = interaction->selected_option_index;
    *out_option_id = task->waiting.options[*out_index].option_id;
    return true;
}

static bool same_waiting_identity(
    const sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task)
{
    if(page == NULL || task == NULL ||
       !page->waiting_selection_initialized ||
       page->task_id != task->task_id ||
       page->waiting_id != task->waiting.waiting_id ||
       page->waiting_option_count != task->waiting.option_count ||
       task->waiting.option_count > SV_HOST_MAX_WAITING_ROWS) {
        return false;
    }
    for(uint8_t index = 0U; index < task->waiting.option_count; ++index) {
        if(page->waiting_option_ids[index] !=
           task->waiting.options[index].option_id) {
            return false;
        }
    }
    return true;
}

static void bind_waiting_selection_glow(
    sv_dashboard_lvgl_detail_page_t *page,
    uint8_t selected_index,
    int32_t visual_y,
    bool transfer_active,
    uint32_t now_ms,
    bool rebind)
{
    if(page == NULL) return;
    if(rebind) {
        for(uint8_t index = 0U;
            index < SV_HOST_MAX_WAITING_ROWS;
            ++index) {
            sv_dashboard_lvgl_selection_glow_set_transfer_active(
                &page->waiting_option_glow[index], false);
            sv_dashboard_lvgl_selection_glow_set_selected_at(
                &page->waiting_option_glow[index], false, now_ms);
            if(page->waiting_option_glow[index].root != NULL) {
                lv_obj_set_y(page->waiting_option_glow[index].root,
                             page->waiting_row_y[index]);
            }
        }
        sv_dashboard_lvgl_selection_glow_set_selected_at(
            &page->waiting_option_glow[selected_index], true, now_ms);
    }
    sv_dashboard_lvgl_selection_glow_t *glow =
        &page->waiting_option_glow[selected_index];
    if(glow->root != NULL) lv_obj_set_y(glow->root, visual_y);
    sv_dashboard_lvgl_selection_glow_set_transfer_active(
        glow, transfer_active);
}

static void reset_waiting_selection(sv_dashboard_lvgl_detail_page_t *page,
                                    uint32_t now_ms)
{
    if(page == NULL) return;
    for(uint8_t index = 0U;
        index < SV_HOST_MAX_WAITING_ROWS;
        ++index) {
        sv_dashboard_lvgl_selection_glow_set_transfer_active(
            &page->waiting_option_glow[index], false);
        sv_dashboard_lvgl_selection_glow_set_selected_at(
            &page->waiting_option_glow[index], false, now_ms);
        page->waiting_option_ids[index] = 0U;
        page->waiting_option_kinds[index] = SV_HOST_WAITING_OPTION_NORMAL;
    }
    sv_dashboard_motion_track_set(&page->waiting_selection_motion, 0);
    page->waiting_selection_progress_q16 = UINT16_MAX;
    page->waiting_id = 0U;
    page->waiting_selected_option_id = 0U;
    page->waiting_option_count = 0U;
    page->waiting_selected_option_index = UINT8_MAX;
    page->waiting_selection_initialized = false;
}

static void settle_waiting_selection(sv_dashboard_lvgl_detail_page_t *page)
{
    if(page == NULL || !page->waiting_selection_initialized) return;
    int32_t target_y = page->waiting_selection_motion.to;
    sv_dashboard_motion_track_set(&page->waiting_selection_motion, target_y);
    page->waiting_selection_progress_q16 = UINT16_MAX;
    bind_waiting_selection_glow(page,
                                page->waiting_selected_option_index,
                                target_y,
                                false,
                                0U,
                                false);
}

static void step_waiting_selection(sv_dashboard_lvgl_detail_page_t *page,
                                   uint32_t now_ms,
                                   bool motion_visible)
{
    if(page == NULL || !page->waiting_selection_initialized) return;
    if(!motion_visible || page->config.reduced_motion) {
        settle_waiting_selection(page);
        return;
    }
    int32_t visual_y = sv_dashboard_motion_track_sample(
        &page->waiting_selection_motion, now_ms);
    page->waiting_selection_progress_q16 =
        sv_dashboard_motion_track_progress_q16(
            &page->waiting_selection_motion, now_ms);
    bind_waiting_selection_glow(
        page,
        page->waiting_selected_option_index,
        visual_y,
        page->waiting_selection_motion.active,
        now_ms,
        false);
}

static void sync_waiting_selection(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task,
    const sv_detail_interaction_t *interaction,
    uint32_t now_ms,
    bool animate)
{
    animate = animate && !page->config.staggered_page_motion;
    uint8_t target_index = UINT8_MAX;
    uint64_t target_option_id = 0U;
    if(page == NULL ||
       !waiting_selection_target(task,
                                 interaction,
                                 &target_index,
                                 &target_option_id)) {
        reset_waiting_selection(page, now_ms);
        return;
    }

    bool same_identity = same_waiting_identity(page, task);
    bool same_target = same_identity &&
        page->waiting_selected_option_id == target_option_id;
    if(same_target) {
        step_waiting_selection(page, now_ms, true);
        return;
    }

    int32_t target_y = page->waiting_row_y[target_index];
    int32_t current_y = page->waiting_selection_initialized ?
        page->waiting_selection_motion.last_sample_value : target_y;
    page->waiting_id = task->waiting.waiting_id;
    page->waiting_option_count = task->waiting.option_count;
    for(uint8_t index = 0U;
        index < SV_HOST_MAX_WAITING_ROWS;
        ++index) {
        page->waiting_option_ids[index] =
            index < task->waiting.option_count ?
                task->waiting.options[index].option_id : 0U;
        page->waiting_option_kinds[index] =
            index < task->waiting.option_count ?
                task->waiting.options[index].kind :
                SV_HOST_WAITING_OPTION_NORMAL;
    }
    page->waiting_selected_option_id = target_option_id;
    page->waiting_selected_option_index = target_index;
    page->waiting_selection_initialized = true;
    if(animate && same_identity && !page->config.reduced_motion) {
        sv_dashboard_motion_track_retarget(
            &page->waiting_selection_motion,
            current_y,
            target_y,
            now_ms,
            SV_DASHBOARD_MOTION_WAITING_SELECTION_MS,
            SV_DASHBOARD_MOTION_EASE_FOLLOW,
            false);
    } else {
        sv_dashboard_motion_track_set(
            &page->waiting_selection_motion, target_y);
    }
    page->waiting_selection_progress_q16 =
        sv_dashboard_motion_track_progress_q16(
            &page->waiting_selection_motion, now_ms);
    bind_waiting_selection_glow(
        page,
        target_index,
        page->waiting_selection_motion.active ? current_y : target_y,
        page->waiting_selection_motion.active,
        now_ms,
        true);
}

static const sv_host_task_t *detail_task(const sv_dashboard_render_state_t *state)
{
    if(state == NULL) return NULL;
    if(state->detail_index < sv_app_workspace_count(&state->workspace)) {
        const sv_host_task_t *indexed = sv_app_workspace_task_at(
            &state->workspace, state->detail_index);
        if(indexed != NULL && indexed->task_id == state->detail_task_id) {
            return indexed;
        }
    }
    /* A host snapshot can reorder the list while Detail remains open. Resolve
     * by stable identity so a transient index mismatch cannot blank the page
     * or force the UI back to Mission. */
    if(state->detail_task_id != 0U) {
        uint8_t count = sv_app_workspace_count(&state->workspace);
        for(uint8_t index = 0U; index < count; ++index) {
            if(state->workspace.tasks[index].task_id == state->detail_task_id) {
                return &state->workspace.tasks[index];
            }
        }
    }
    return NULL;
}

static bool current_marker_rotation_active(
    const sv_dashboard_lvgl_detail_page_t *page)
{
    return page != NULL && page->current_spinner != NULL &&
           page->state == SV_HOST_TASK_RUN && !page->config.reduced_motion &&
           !lv_obj_has_flag(page->current_spinner, LV_OBJ_FLAG_HIDDEN);
}

static void step_current_marker_rotation(
    sv_dashboard_lvgl_detail_page_t *page,
    uint32_t now_ms,
    bool periodic_enabled)
{
    if(page == NULL || page->current_spinner == NULL) return;
    if(!current_marker_rotation_active(page)) {
        lv_arc_set_rotation(page->current_spinner, 180);
        return;
    }
    if(!periodic_enabled) return;
    uint32_t elapsed = now_ms %
        SV_DASHBOARD_MOTION_PROGRESS_SPINNER_PERIOD_MS;
    lv_arc_set_rotation(
        page->current_spinner,
        180 + (int32_t)((elapsed * 360U) /
                        SV_DASHBOARD_MOTION_PROGRESS_SPINNER_PERIOD_MS));
}

static void start_header_marker_motion(sv_dashboard_lvgl_detail_page_t *page,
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
        &page->header_marker, period_ms, repeat_count,
        minimum, maximum, now_ms);
}

static int32_t detail_max_scroll(int32_t content_height,
                                 int32_t viewport_height)
{
    int32_t maximum = content_height - viewport_height;
    return maximum > 0 ? maximum : 0;
}

static int32_t detail_content_height(
    const sv_dashboard_lvgl_detail_page_t *page,
    sv_dashboard_lvgl_detail_surface_t surface)
{
    (void)surface;
    return page->document_content_height > 0 ?
        page->document_content_height : page->viewport_height;
}

static int32_t clamp_detail_scroll(const sv_dashboard_lvgl_detail_page_t *page,
                                   int32_t value,
                                   int32_t content_height)
{
    int32_t maximum = detail_max_scroll(content_height,
                                        page->viewport_height);
    if(value > 0) return 0;
    if(value < -maximum) return -maximum;
    return value;
}

static void consume_detail_scroll(sv_dashboard_lvgl_detail_page_t *page,
                                  const sv_dashboard_render_state_t *state,
                                  uint32_t now_ms)
{
    if(state->scroll_intent_sequence == page->scroll_sequence_consumed) {
        return;
    }

    int32_t content_height = detail_content_height(page,
                                                   page->surface);
    int32_t target = page->scroll_y;
    if(state->detail_interaction.document_scroll_max > 0) {
        target = -state->detail_interaction.document_scroll_y;
    }
    switch(state->scroll_intent) {
    case SV_DASHBOARD_SCROLL_BY:
        if(state->detail_interaction.document_scroll_max <= 0) {
            target -= state->scroll_delta;
        }
        break;
    case SV_DASHBOARD_SCROLL_TOP:
        target = 0;
        break;
    case SV_DASHBOARD_SCROLL_BOTTOM:
        target = -detail_max_scroll(content_height,
                                    page->viewport_height);
        break;
    case SV_DASHBOARD_SCROLL_NONE:
    default:
        break;
    }
    target = clamp_detail_scroll(page, target, content_height);
    int32_t current = sv_dashboard_motion_track_sample(
        &page->scroll_motion, now_ms);
    sv_dashboard_motion_track_retarget(
        &page->scroll_motion, current, target, now_ms,
        SV_DASHBOARD_MOTION_SCROLL_MS, SV_DASHBOARD_MOTION_EASE_OUT,
        page->config.reduced_motion || page->config.staggered_page_motion);
    page->scroll_y = target;
    page->scroll_sequence_consumed = state->scroll_intent_sequence;
}
static sv_dashboard_lvgl_detail_surface_t detail_surface(
    const sv_dashboard_render_state_t *state)
{
    if(state != NULL && state->detail_voice_visible) {
        return SV_DASHBOARD_LVGL_DETAIL_SURFACE_VOICE;
    }
    return SV_DASHBOARD_LVGL_DETAIL_SURFACE_MAIN;
}

static int32_t detail_surface_scroll_y(
    sv_dashboard_lvgl_detail_surface_t surface,
    const sv_detail_interaction_t *interaction)
{
    if(interaction == NULL) return 0;
    if(interaction->document_scroll_max > 0) {
        return interaction->document_scroll_y;
    }
    switch(surface) {
    case SV_DASHBOARD_LVGL_DETAIL_SURFACE_HISTORY:
        return interaction->history_scroll_y;
    case SV_DASHBOARD_LVGL_DETAIL_SURFACE_CONTEXT:
        return interaction->context_scroll_y;
    case SV_DASHBOARD_LVGL_DETAIL_SURFACE_VOICE:
    case SV_DASHBOARD_LVGL_DETAIL_SURFACE_MAIN:
    default:
        return interaction->main_scroll_y;
    }
}

static void layout_detail_document(
    sv_dashboard_lvgl_detail_page_t *page,
    bool detail_voice_visible)
{
    const sv_dashboard_lvgl_detail_document_input_t input = {
        .visible = {
            [SV_DASHBOARD_DETAIL_DOCUMENT_CONTEXT] = false,
            /* History remains wire-compatible but is not a Screen surface.
             * Primary layout must not depend on optional history payloads. */
            [SV_DASHBOARD_DETAIL_DOCUMENT_HISTORY] = false,
            [SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY] = true,
            [SV_DASHBOARD_DETAIL_DOCUMENT_VOICE] =
                detail_voice_visible,
        },
        .height = {
            [SV_DASHBOARD_DETAIL_DOCUMENT_CONTEXT] =
                page->context_content_height,
            [SV_DASHBOARD_DETAIL_DOCUMENT_HISTORY] =
                page->history_content_height,
            [SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY] =
                page->main_content_height,
            [SV_DASHBOARD_DETAIL_DOCUMENT_VOICE] =
                page->voice_content_height,
        },
        .viewport_height = page->viewport_height,
    };
    sv_dashboard_lvgl_detail_document_layout(
        &input, &page->document_layout);
    page->document_content_height = page->document_layout.content_height;

    lv_obj_t *roots[SV_DASHBOARD_DETAIL_DOCUMENT_SECTION_COUNT] = {
        [SV_DASHBOARD_DETAIL_DOCUMENT_CONTEXT] = page->context_content,
        [SV_DASHBOARD_DETAIL_DOCUMENT_HISTORY] = page->history_content,
        [SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY] = page->main_content,
        [SV_DASHBOARD_DETAIL_DOCUMENT_VOICE] = page->voice.root,
    };
    for(uint8_t section = 0U;
        section < SV_DASHBOARD_DETAIL_DOCUMENT_SECTION_COUNT;
        ++section) {
        set_hidden(roots[section], !page->document_layout.visible[section]);
        if(page->document_layout.visible[section]) {
            lv_obj_set_y(roots[section], page->document_layout.y[section]);
        }
    }
    sv_dashboard_lvgl_timeline_set_hidden(&page->history_timeline, true);
    sv_dashboard_lvgl_voice_panel_set_hidden(
        &page->voice,
        !page->document_layout.visible[SV_DASHBOARD_DETAIL_DOCUMENT_VOICE]);
    lv_obj_set_height(page->track, page->document_content_height);
}

static void apply_detail_shell_layout(sv_dashboard_lvgl_detail_page_t *page,
                                      bool full_height)
{
    if(page->full_height_viewport == full_height) return;

    page->full_height_viewport = full_height;
    if(full_height) {
        set_hidden(page->section_rule, true);
        lv_obj_set_pos(page->viewport,
                       0,
                       SV_DASHBOARD_LVGL_DETAIL_LOADING_VIEWPORT_Y);
        lv_obj_set_size(page->viewport,
                        SV_DASHBOARD_LVGL_SCREEN_W,
                        SV_DASHBOARD_LVGL_DETAIL_LOADING_VIEWPORT_H);
        page->viewport_height = SV_DASHBOARD_LVGL_DETAIL_LOADING_VIEWPORT_H;
    } else {
        set_hidden(page->section_rule, false);
        lv_obj_set_pos(page->viewport,
                       0,
                       SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_Y);
        lv_obj_set_size(page->viewport,
                        SV_DASHBOARD_LVGL_SCREEN_W,
                        SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_H);
        page->viewport_height = SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_H;
    }

    /* Geometry mode changes must preserve the document position. The core
     * remains the owner of scroll intent; the renderer only retargets the
     * retained track after the new viewport is known. */
    page->scroll_y = clamp_detail_scroll(
        page, page->scroll_y, page->document_content_height);
}

static lv_color_t detail_section_color(
    const sv_host_task_t *task,
    sv_dashboard_lvgl_detail_surface_t surface)
{
    if(surface == SV_DASHBOARD_LVGL_DETAIL_SURFACE_HISTORY ||
       surface == SV_DASHBOARD_LVGL_DETAIL_SURFACE_CONTEXT ||
       (surface == SV_DASHBOARD_LVGL_DETAIL_SURFACE_MAIN &&
        task->state == SV_HOST_TASK_CHECK)) {
        return lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT);
    }
    return status_color(task->state);
}

static void set_detail_section_labels(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task,
    uint32_t now_ms,
    bool animate_title)
{
    sv_dashboard_lvgl_detail_section_header_render(
        &page->history_section_header,
        "History",
        "",
        lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT),
        page->config.history_meta,
        now_ms,
        animate_title);

    char context_meta[64];
    (void)snprintf(context_meta,
                   sizeof(context_meta),
                   "%u item%s",
                   task->detail_context_item_count,
                   task->detail_context_item_count == 1U ? "" : "s");
    sv_dashboard_lvgl_detail_section_header_render(
        &page->context_section_header,
        "Context",
        context_meta,
        lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT),
        page->config.history_meta,
        now_ms,
        animate_title);

    char meta[64] = {0};
    const char *title = detail_status_label(task->state);
    if(task->state == SV_HOST_TASK_CHECK || task->state == SV_HOST_TASK_IDLE) {
        if(task->state == SV_HOST_TASK_CHECK) title = "Done";
        if(task->elapsed_seconds > 0U) {
            (void)snprintf(meta,
                           sizeof(meta),
                           "Worked for %um %02us",
                           task->elapsed_seconds / 60U,
                           task->elapsed_seconds % 60U);
        }
    } else if(task->state == SV_HOST_TASK_INPUT ||
              task->state == SV_HOST_TASK_APPROVE) {
        title = "Waiting";
        (void)snprintf(meta, sizeof(meta), "%s", s_detail_waiting_hint);
    } else if(task->state == SV_HOST_TASK_ERROR) {
        title = "Error";
        if(task->elapsed_seconds > 0U) {
            (void)snprintf(meta,
                           sizeof(meta),
                           "Failed after %um %02us",
                           task->elapsed_seconds / 60U,
                           task->elapsed_seconds % 60U);
        }
    } else if(task->state == SV_HOST_TASK_RUN && task->elapsed_seconds > 0U) {
        (void)snprintf(meta,
                       sizeof(meta),
                       "Thinking for %um",
                       task->elapsed_seconds / 60U);
    }
    if(meta[0] == '\0') {
        (void)snprintf(meta,
                       sizeof(meta),
                       "%s",
                       sv_app_provider_name(task->provider));
    }

    /* One retained primary header owns every task state. Swapping separate
     * Working/non-Working objects would turn a semantic transition into an
     * abrupt visibility change and bypass the character roll. */
    sv_dashboard_lvgl_detail_section_header_set_hidden(
        &page->fixed_section_header, true);
    sv_dashboard_lvgl_detail_section_header_set_hidden(
        &page->working_section_header, false);
    sv_dashboard_lvgl_detail_section_header_set_hidden(
        &page->history_section_header, true);
    sv_dashboard_lvgl_detail_section_header_set_hidden(
        &page->context_section_header, !page->context_available);
    sv_dashboard_lvgl_detail_section_header_render(
        &page->working_section_header,
        title,
        meta,
        detail_section_color(task, SV_DASHBOARD_LVGL_DETAIL_SURFACE_MAIN),
        page->config.meta,
        now_ms,
        animate_title);
}

static bool task_has_waiting_content(const sv_host_task_t *task)
{
    return task != NULL && task->waiting.waiting_id != 0U &&
           sv_dashboard_lvgl_detail_waiting_visible(task);
}

static void bind_waiting_content_identity(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task)
{
    if(page == NULL) return;
    page->waiting_content_bound_id = task_has_waiting_content(task) ?
        task->waiting.waiting_id : 0U;
}

static void present_waiting_content(sv_dashboard_lvgl_detail_page_t *page,
                                    int32_t y,
                                    lv_opa_t opacity)
{
    if(page == NULL || page->waiting_content == NULL) return;
    page->waiting_content_y = y;
    page->waiting_content_opa = opacity;
    lv_obj_set_y(page->waiting_content, y);
    lv_obj_set_style_opa(page->waiting_content, opacity, 0);
}

static void cache_pending_waiting(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task,
    const sv_dashboard_render_state_t *state)
{
    if(page == NULL || task == NULL || state == NULL) return;
    page->pending_waiting_task = *task;
    page->pending_waiting_task.voice_transcript = NULL;
    page->pending_waiting_task.working_history = NULL;
    page->pending_waiting_task.prompt_history = NULL;
    page->pending_waiting_task.working_items = NULL;
    page->pending_waiting_interaction = state->detail_interaction;
    page->pending_waiting_voice_visible = state->detail_voice_visible;
    page->pending_waiting_valid = true;
    page->waiting_content_target_id = task->waiting.waiting_id;
}

static bool waiting_transition_target_direction(
    const sv_dashboard_lvgl_detail_page_t *page,
    const sv_dashboard_render_state_t *state,
    const sv_host_task_t *task,
    int8_t *out_direction)
{
    if(page == NULL || state == NULL || task == NULL ||
       out_direction == NULL) {
        return false;
    }
    const sv_dashboard_waiting_transition_t *transition =
        &state->waiting_transition;
    if(transition->kind == SV_DASHBOARD_WAITING_TRANSITION_NONE ||
       transition->sequence == 0U ||
       transition->sequence ==
           page->waiting_transition_sequence_consumed ||
       transition->task_id != task->task_id ||
       transition->target_waiting_id != task->waiting.waiting_id) {
        return false;
    }
    *out_direction = transition->kind ==
            SV_DASHBOARD_WAITING_TRANSITION_BACK ? -1 : 1;
    return true;
}

static bool waiting_transition_direction(
    const sv_dashboard_lvgl_detail_page_t *page,
    const sv_dashboard_render_state_t *state,
    const sv_host_task_t *task,
    int8_t *out_direction)
{
    return waiting_transition_target_direction(
               page, state, task, out_direction) &&
           state->waiting_transition.source_waiting_id ==
               page->waiting_content_bound_id;
}

static void start_waiting_content_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task,
    const sv_dashboard_render_state_t *state,
    uint32_t now_ms,
    int8_t direction,
    bool hold_confirmation)
{
    cache_pending_waiting(page, task, state);
    settle_waiting_selection(page);
    page->waiting_content_direction = direction < 0 ? -1 : 1;
    page->waiting_content_exit_from_y = page->waiting_content_y;
    page->waiting_content_exit_from_opa = page->waiting_content_opa;
    page->waiting_content_phase = hold_confirmation ?
        SV_DASHBOARD_WAITING_CONTENT_HOLD :
        SV_DASHBOARD_WAITING_CONTENT_EXIT;
    page->waiting_content_started_ms = now_ms;
    page->waiting_content_generation++;
    if(page->waiting_content_generation == 0U) {
        page->waiting_content_generation = 1U;
    }
    page->waiting_transition_sequence_consumed =
        state->waiting_transition.sequence;
    page->input_sequence_consumed = state->detail_input_sequence;
}

static void start_waiting_content_enter(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_dashboard_render_state_t *state,
    uint32_t now_ms,
    int8_t direction)
{
    if(page == NULL || state == NULL) return;
    settle_waiting_selection(page);
    page->waiting_content_direction = direction < 0 ? -1 : 1;
    page->waiting_content_phase = SV_DASHBOARD_WAITING_CONTENT_ENTER;
    page->waiting_content_started_ms = now_ms;
    page->waiting_content_generation++;
    if(page->waiting_content_generation == 0U) {
        page->waiting_content_generation = 1U;
    }
    page->waiting_transition_sequence_consumed =
        state->waiting_transition.sequence;
    page->input_sequence_consumed = state->detail_input_sequence;
    present_waiting_content(
        page,
        page->waiting_content_direction *
            SV_DASHBOARD_MOTION_WAITING_TRANSLATION_PX,
        LV_OPA_TRANSP);
}

static void swap_pending_waiting(sv_dashboard_lvgl_detail_page_t *page,
                                 uint32_t now_ms)
{
    if(page == NULL || !page->pending_waiting_valid) return;
    sv_dashboard_lvgl_detail_main_render(
        page, &page->pending_waiting_task,
        &page->pending_waiting_interaction);
    sync_waiting_selection(page,
                           &page->pending_waiting_task,
                           &page->pending_waiting_interaction,
                           now_ms,
                           false);
    layout_detail_document(page, page->pending_waiting_voice_visible);
    bind_waiting_content_identity(page, &page->pending_waiting_task);
    page->state = page->pending_waiting_task.state;

    int32_t content_height = detail_content_height(
        page, SV_DASHBOARD_LVGL_DETAIL_SURFACE_MAIN);
    int32_t target =
        page->pending_waiting_interaction.document_scroll_max > 0 ?
            -page->pending_waiting_interaction.document_scroll_y :
            -detail_surface_scroll_y(
                SV_DASHBOARD_LVGL_DETAIL_SURFACE_MAIN,
                &page->pending_waiting_interaction);
    target = clamp_detail_scroll(page, target, content_height);
    page->scroll_y = target;
    sv_dashboard_motion_track_set(&page->scroll_motion, target);
    lv_obj_set_y(page->track, target);
    sv_dashboard_lvgl_scrollbar_set(
        &page->scrollbar,
        -target,
        content_height,
        page->viewport_height,
        status_color(page->pending_waiting_task.state));
    page->pending_waiting_valid = false;
}

static void cancel_waiting_content_transition(
    sv_dashboard_lvgl_detail_page_t *page)
{
    if(page == NULL) return;
    page->waiting_content_phase = SV_DASHBOARD_WAITING_CONTENT_STABLE;
    page->waiting_content_started_ms = 0U;
    page->waiting_content_target_id = page->waiting_content_bound_id;
    page->pending_waiting_valid = false;
    present_waiting_content(page, 0, LV_OPA_COVER);
}

static void settle_waiting_content_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    uint32_t now_ms)
{
    if(page == NULL) return;
    if(page->pending_waiting_valid) swap_pending_waiting(page, now_ms);
    cancel_waiting_content_transition(page);
}

static uint16_t waiting_phase_progress(uint32_t elapsed,
                                       uint32_t duration)
{
    if(elapsed >= duration) return UINT16_MAX;
    return (uint16_t)(((uint64_t)elapsed * UINT16_MAX) / duration);
}

static void step_waiting_content_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    uint32_t now_ms)
{
    if(page == NULL ||
       page->waiting_content_phase == SV_DASHBOARD_WAITING_CONTENT_STABLE) {
        return;
    }
    if(page->config.reduced_motion) {
        settle_waiting_content_transition(page, now_ms);
        return;
    }

    for(uint8_t advance = 0U; advance < 3U; ++advance) {
        uint32_t elapsed = now_ms >= page->waiting_content_started_ms ?
            now_ms - page->waiting_content_started_ms : 0U;
        if(page->waiting_content_phase == SV_DASHBOARD_WAITING_CONTENT_HOLD) {
            if(elapsed < SV_DASHBOARD_MOTION_WAITING_CONFIRM_MS) return;
            page->waiting_content_phase = SV_DASHBOARD_WAITING_CONTENT_EXIT;
            page->waiting_content_started_ms +=
                SV_DASHBOARD_MOTION_WAITING_CONFIRM_MS;
            continue;
        }
        if(page->waiting_content_phase == SV_DASHBOARD_WAITING_CONTENT_EXIT) {
            uint16_t linear = waiting_phase_progress(
                elapsed, SV_DASHBOARD_MOTION_WAITING_EXIT_MS);
            uint16_t eased = sv_dashboard_motion_ease_q16(
                SV_DASHBOARD_MOTION_EASE_OUT, linear);
            int32_t target_y =
                -page->waiting_content_direction *
                SV_DASHBOARD_MOTION_WAITING_TRANSLATION_PX;
            present_waiting_content(
                page,
                sv_dashboard_motion_lerp(
                    page->waiting_content_exit_from_y, target_y, eased),
                (lv_opa_t)sv_dashboard_motion_lerp(
                    page->waiting_content_exit_from_opa,
                    LV_OPA_TRANSP,
                    eased));
            if(linear != UINT16_MAX) return;
            if(!page->pending_waiting_valid) {
                cancel_waiting_content_transition(page);
                return;
            }
            swap_pending_waiting(page, now_ms);
            page->waiting_content_phase = SV_DASHBOARD_WAITING_CONTENT_ENTER;
            page->waiting_content_started_ms +=
                SV_DASHBOARD_MOTION_WAITING_EXIT_MS;
            present_waiting_content(
                page,
                page->waiting_content_direction *
                    SV_DASHBOARD_MOTION_WAITING_TRANSLATION_PX,
                LV_OPA_TRANSP);
            continue;
        }
        if(page->waiting_content_phase == SV_DASHBOARD_WAITING_CONTENT_ENTER) {
            uint16_t linear = waiting_phase_progress(
                elapsed, SV_DASHBOARD_MOTION_WAITING_ENTER_MS);
            uint16_t eased = sv_dashboard_motion_ease_q16(
                SV_DASHBOARD_MOTION_EASE_OUT, linear);
            present_waiting_content(
                page,
                sv_dashboard_motion_lerp(
                    page->waiting_content_direction *
                        SV_DASHBOARD_MOTION_WAITING_TRANSLATION_PX,
                    0,
                    eased),
                (lv_opa_t)sv_dashboard_motion_lerp(
                    LV_OPA_TRANSP,
                    LV_OPA_COVER,
                    eased));
            if(linear != UINT16_MAX) return;
            cancel_waiting_content_transition(page);
            return;
        }
    }
}

static bool update_waiting_content_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task,
    const sv_dashboard_render_state_t *state,
    uint32_t now_ms,
    bool motion_visible)
{
    bool target_waiting = task_has_waiting_content(task);
    bool active = page->waiting_content_phase !=
                  SV_DASHBOARD_WAITING_CONTENT_STABLE;
    if(active && (!target_waiting || page->task_id != task->task_id)) {
        cancel_waiting_content_transition(page);
        return false;
    }
    if(!target_waiting || page->waiting_content_bound_id == 0U ||
       page->waiting_content_bound_id == task->waiting.waiting_id) {
        if(active && target_waiting &&
           page->waiting_content_bound_id == task->waiting.waiting_id &&
           page->waiting_content_phase != SV_DASHBOARD_WAITING_CONTENT_ENTER) {
            cancel_waiting_content_transition(page);
        }
        return page->waiting_content_phase ==
                   SV_DASHBOARD_WAITING_CONTENT_HOLD ||
               page->waiting_content_phase ==
                   SV_DASHBOARD_WAITING_CONTENT_EXIT;
    }

    if(active) {
        int8_t latest_direction = 0;
        bool latest_directional = waiting_transition_direction(
            page, state, task, &latest_direction);
        if(latest_directional ||
           page->waiting_content_phase == SV_DASHBOARD_WAITING_CONTENT_ENTER) {
            start_waiting_content_transition(
                page, task, state, now_ms,
                latest_directional ? latest_direction :
                                     page->waiting_content_direction,
                false);
        } else {
            cache_pending_waiting(page, task, state);
        }
        return true;
    }

    int8_t direction = 0;
    bool directional = waiting_transition_direction(
        page, state, task, &direction);
    if(!directional || !motion_visible || page->config.reduced_motion) {
        return false;
    }
    start_waiting_content_transition(
        page, task, state, now_ms, direction, true);
    return true;
}

static void step_handoff(sv_dashboard_lvgl_detail_page_t *page,
                         uint32_t now_ms)
{
    if(page->handoff_pending) {
        page->handoff_pending = false;
        page->handoff_active = true;
        page->handoff_started_ms = now_ms;
        lv_obj_set_style_opa(page->handoff_overlay, LV_OPA_COVER, 0);
        lv_obj_clear_flag(page->handoff_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(page->handoff_overlay);
    }
    if(!page->handoff_active) return;

    uint32_t elapsed = now_ms - page->handoff_started_ms;
    if(elapsed >= SV_DASHBOARD_MOTION_ERROR_HOLD_MS) {
        page->handoff_active = false;
        lv_obj_add_flag(page->handoff_overlay, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if(page->config.reduced_motion) return;
    uint16_t linear = (uint16_t)(
        ((uint64_t)elapsed * 65535U) /
        SV_DASHBOARD_MOTION_ERROR_HOLD_MS);
    uint16_t eased = sv_dashboard_motion_ease_q16(
        SV_DASHBOARD_MOTION_EASE_OUT, linear);
    lv_obj_set_style_opa(
        page->handoff_overlay,
        (lv_opa_t)sv_dashboard_motion_lerp(
            LV_OPA_COVER, LV_OPA_TRANSP, eased),
        0);
}

static void step_detail_motion_controllers(
    sv_dashboard_lvgl_detail_page_t *page,
    uint32_t now_ms,
    bool motion_visible,
    uint8_t periodic_budget,
    uint8_t logical_budget,
    uint8_t animated_budget)
{
    if(!motion_visible) {
        settle_waiting_content_transition(page, now_ms);
        settle_content_transition(page, now_ms);
        settle_waiting_selection(page);
        sv_dashboard_lvgl_status_glow_stop(&page->header_marker);
        page->logical_controller_count = 0U;
        page->periodic_controller_count = 0U;
        page->animated_node_count = 0U;
        return;
    }

    /* Each one-shot transaction owns one logical controller and one retained
     * animated root; periodic effects may only consume the remainder. */
    step_handoff(page, now_ms);
    const uint8_t one_shot_count = (uint8_t)(
        page->scroll_motion.active +
        page->waiting_selection_motion.active +
        page->handoff_active +
        (page->waiting_content_phase !=
             SV_DASHBOARD_WAITING_CONTENT_STABLE) +
        (page->content_phase != SV_DASHBOARD_DETAIL_CONTENT_STABLE));
    sv_dashboard_motion_budget_t budget = sv_dashboard_motion_budget_begin(
        periodic_budget, animated_budget, logical_budget,
        one_shot_count, one_shot_count);
    page->periodic_controller_count = 0U;
    page->animated_node_count = 0U;
    bool voice_enabled =
        page->document_layout.visible[SV_DASHBOARD_DETAIL_DOCUMENT_VOICE] &&
        sv_dashboard_lvgl_voice_panel_motion_active(&page->voice) &&
        sv_dashboard_motion_budget_try_acquire(&budget, 1U);
    sv_dashboard_lvgl_voice_panel_step(&page->voice, now_ms, voice_enabled);

    bool progress_spinner_enabled =
        current_marker_rotation_active(page) &&
        sv_dashboard_motion_budget_try_acquire(&budget, 1U);
    step_current_marker_rotation(
        page, now_ms, progress_spinner_enabled);

    bool activity_enabled =
        sv_dashboard_lvgl_detail_section_header_activity_motion_active(
            &page->working_section_header) &&
        sv_dashboard_motion_budget_try_acquire(
            &budget, SV_DASHBOARD_LVGL_ACTIVITY_DOT_COUNT);
    sv_dashboard_lvgl_detail_section_header_tick_activity(
        &page->fixed_section_header, now_ms, false);
    sv_dashboard_lvgl_detail_section_header_tick_activity(
        &page->working_section_header, now_ms, activity_enabled);
    sv_dashboard_lvgl_detail_section_header_tick_activity(
        &page->history_section_header, now_ms, false);
    sv_dashboard_lvgl_detail_section_header_tick_activity(
        &page->context_section_header, now_ms, false);

    bool marker_enabled =
        sv_dashboard_lvgl_status_glow_is_active(&page->header_marker) &&
        sv_dashboard_motion_budget_try_acquire(&budget, 1U);
    sv_dashboard_lvgl_status_glow_step(
        &page->header_marker, now_ms, marker_enabled);
    bool waiting_glow_consumed = false;
    for(uint8_t index = 0U;
        index < SV_HOST_MAX_WAITING_ROWS;
        ++index) {
        bool enabled = !waiting_glow_consumed &&
            sv_dashboard_lvgl_selection_glow_is_active(
                &page->waiting_option_glow[index]) &&
            sv_dashboard_motion_budget_try_acquire(&budget, 1U);
        sv_dashboard_lvgl_selection_glow_step(
            &page->waiting_option_glow[index], now_ms, enabled);
        if(enabled) {
            waiting_glow_consumed = true;
        }
    }
    page->periodic_controller_count = budget.periodic_used;
    page->animated_node_count = (uint8_t)(
        one_shot_count + budget.animated_used);
    page->logical_controller_count = (uint8_t)(
        one_shot_count + page->periodic_controller_count);
}

void sv_dashboard_lvgl_detail_page_render(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_dashboard_render_state_t *state,
    uint32_t now_ms,
    bool motion_visible,
    uint8_t periodic_budget,
    uint8_t logical_budget,
    uint8_t animated_budget)
{
    const sv_host_task_t *task = detail_task(state);
    if(task == NULL) return;
    sv_dashboard_lvgl_detail_surface_t surface =
        detail_surface(state);
    bool detail_input_changed = state->detail_input_sequence !=
                                page->input_sequence_consumed;
    bool same_task = page->task_id != 0U && page->task_id == task->task_id;
    bool retained_document = same_task && page->document_initialized;
    int32_t previous_main_start =
        page->document_layout.y[SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY];
    bool surface_changed = page->task_id != task->task_id ||
                           page->surface != surface;
    /* The title bar is fixed for every Detail state. With section titles in
     * the document, no second fixed-header band remains below it. */
    bool full_height_viewport = true;
    apply_detail_shell_layout(page, full_height_viewport);
    if(!motion_visible || page->config.reduced_motion) {
        settle_waiting_content_transition(page, now_ms);
        settle_content_transition(page, now_ms);
    }
    bool semantic_state_changed = page->task_id != task->task_id ||
                                  page->state != task->state;
    bool same_task_state_changed = page->task_id == task->task_id &&
                                   page->state != task->state;
    bool target_waiting = task_has_waiting_content(task);
    bool rendered_waiting = page->waiting_content_bound_id != 0U;
    bool waiting_to_waiting = same_task && rendered_waiting && target_waiting;
    bool content_replacement_changed = same_task && !waiting_to_waiting &&
        (same_task_state_changed || rendered_waiting != target_waiting);
    bool reclassified_waiting = false;
    bool reclassified_waiting_enter = false;
    int8_t reclassified_waiting_direction = 0;
    if(page->content_phase != SV_DASHBOARD_DETAIL_CONTENT_STABLE &&
       same_task && target_waiting) {
        reclassified_waiting_enter = page->content_transition_swapped &&
            waiting_transition_target_direction(
                page, state, task, &reclassified_waiting_direction);
        cancel_content_transition(page);
        reclassified_waiting = true;
    }
    if(page->waiting_selection_motion.active &&
       (page->content_phase != SV_DASHBOARD_DETAIL_CONTENT_STABLE ||
        page->task_id != task->task_id || page->state != task->state)) {
        settle_waiting_selection(page);
    }
    if(page->content_phase != SV_DASHBOARD_DETAIL_CONTENT_STABLE &&
       page->task_id == task->task_id &&
       (page->content_target_sequence != task->sequence ||
        page->state != task->state ||
        (page->pending_content_valid &&
         task_has_waiting_content(&page->pending_content_task) !=
             target_waiting))) {
        /* Every newer snapshot replaces the bounded pending payload. */
        cache_pending_content(page, task, state);
        page->state = task->state;
        if(page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_FADE_IN) {
            swap_pending_content(page, now_ms);
        }
    }
    bool hold_waiting_content = false;
    if(page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_STABLE) {
        hold_waiting_content = update_waiting_content_transition(
            page, task, state, now_ms, motion_visible);
        if(hold_waiting_content) {
            page->input_sequence_consumed = state->detail_input_sequence;
            detail_input_changed = false;
        }
    } else if(page->waiting_content_phase !=
              SV_DASHBOARD_WAITING_CONTENT_STABLE) {
        cancel_waiting_content_transition(page);
    }
    if(content_replacement_changed && !reclassified_waiting &&
       page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_STABLE &&
       motion_visible &&
       !page->config.reduced_motion) {
        cancel_waiting_content_transition(page);
        hold_waiting_content = false;
        page->retained_section_header_y =
            lv_obj_get_y(page->working_section_header.root);
        cache_pending_content(page, task, state);
        page->input_sequence_consumed = state->detail_input_sequence;
        detail_input_changed = false;
        page->content_phase = SV_DASHBOARD_DETAIL_CONTENT_LEAD;
        page->content_transition_started_ms = now_ms;
        page->content_transition_swapped = false;
        lv_obj_set_style_bg_opa(
            page->main_content_transition, LV_OPA_TRANSP, 0);
        lv_obj_add_flag(
            page->main_content_transition, LV_OBJ_FLAG_HIDDEN);
    }
    if(semantic_state_changed) {
        sv_dashboard_lvgl_status_glow_set_color(
            &page->header_marker,
            marker_color(task->state));
        sv_dashboard_lvgl_status_glow_set_scale(
            &page->header_marker,
            SV_DASHBOARD_LVGL_MARKER_HALO_SCALE,
            SV_DASHBOARD_LVGL_MARKER_CORE_SCALE);
        start_header_marker_motion(page, task->state, now_ms);
        page->state = task->state;
    }
    const char *header_title = task->title[0] != '\0' ? task->title : "Untitled task";
    (void)cache_text(page->header_title_text,
                     sizeof(page->header_title_text), header_title);
    sv_dashboard_lvgl_text_roll_set(
        &page->header_title_roll,
        page->header_title_text,
        lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT),
        now_ms,
        same_task && motion_visible && !page->config.reduced_motion);
    /* Keep the previous primary document visible through the lead and fade
     * out phases. The first frame after the mask reaches full opacity is the
     * sole content swap point; subsequent frames render the latest state
     * normally while the mask fades away. This keeps History live and avoids
     * retaining a borrowed task pointer across frames. */
    bool render_main = !hold_waiting_content &&
        (page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_STABLE ||
         page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_FADE_IN ||
         page->content_transition_swapped);
    if(render_main) {
        sv_dashboard_lvgl_detail_main_render(
            page, task, &state->detail_interaction);
        sync_waiting_selection(
            page,
            task,
            &state->detail_interaction,
            now_ms,
            detail_input_changed && motion_visible &&
                page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_STABLE);
        bind_waiting_content_identity(page, task);
        if(reclassified_waiting_enter) {
            start_waiting_content_enter(
                page, state, now_ms, reclassified_waiting_direction);
        }
        if(page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_FADE_OUT) {
            page->content_transition_swapped = true;
        }
    }
    /* Do not build the hidden History surface or use it to size Primary.
     * Legacy Working steps, when present, are rendered by detail_main. */
    page->history_available = false;
    page->history_content_height = 0;
    /* Context payload remains protocol-compatible but has no Screen surface. */
    page->context_available = false;
    page->context_content_height = 0;
    sv_dashboard_lvgl_detail_voice_render(page, state, now_ms);
    set_detail_section_labels(
        page, task, now_ms, motion_visible && !page->config.reduced_motion);
    if(page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_LEAD ||
       page->content_phase == SV_DASHBOARD_DETAIL_CONTENT_FADE_OUT) {
        lv_obj_set_y(page->working_section_header.root,
                     page->retained_section_header_y);
    }
    bool activity_active = task->state == SV_HOST_TASK_RUN;
    sv_dashboard_lvgl_detail_section_header_set_activity(
        &page->working_section_header,
        activity_active,
        motion_visible,
        activity_active && (semantic_state_changed || surface_changed),
        now_ms);
    layout_detail_document(page, state->detail_voice_visible);
    keep_content_transition_on_top(page);
    if(retained_document && !page->history_rebase_pending) {
        int32_t rebase_delta = page->document_layout.y[
            SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY] - previous_main_start;
        if(rebase_delta != 0) {
            page->pending_history_rebase_delta = rebase_delta;
            page->history_rebase_pending = true;
        }
    }

    bool detail_rebase_changed = state->detail_rebase_sequence !=
                                 page->rebase_sequence_consumed;
    if(detail_input_changed || detail_rebase_changed || surface_changed ||
       !page->document_initialized) {
        int32_t content_height = detail_content_height(page, surface);
        int32_t target = state->detail_interaction.document_scroll_max > 0 ?
            -state->detail_interaction.document_scroll_y :
            -detail_surface_scroll_y(surface, &state->detail_interaction);
        if(!page->document_initialized) {
            target = -page->document_layout.y[
                SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY];
        }
        target = clamp_detail_scroll(page, target, content_height);
        if(!page->document_initialized ||
           (detail_input_changed && state->detail_scroll_continuous)) {
            /* Hold deltas already integrate elapsed time. Tweening each one
             * again adds a second ramp and makes the initial hold crawl. */
            sv_dashboard_motion_track_set(&page->scroll_motion, target);
        } else {
            int32_t current = sv_dashboard_motion_track_sample(
                &page->scroll_motion, now_ms);
            sv_dashboard_motion_track_retarget(
                &page->scroll_motion, current, target, now_ms,
                SV_DASHBOARD_MOTION_SCROLL_MS,
                SV_DASHBOARD_MOTION_EASE_OUT,
                page->config.reduced_motion || page->config.staggered_page_motion);
        }
        page->scroll_y = target;
        page->input_sequence_consumed =
            state->detail_input_sequence;
        page->rebase_sequence_consumed =
            state->detail_rebase_sequence;
        page->document_initialized = true;
    }
    page->surface = surface;
    int32_t content_height = detail_content_height(page, surface);
    page->task_id = task->task_id;
    if(state->scroll_intent_sequence !=
       page->scroll_sequence_consumed) {
        consume_detail_scroll(page, state, now_ms);
    }

    page->scroll_progress_q16 = sv_dashboard_motion_track_progress_q16(
        &page->scroll_motion, now_ms);
    int32_t visible_scroll = sv_dashboard_motion_track_sample(
        &page->scroll_motion, now_ms);
    lv_obj_set_y(page->track, visible_scroll);
    sv_dashboard_lvgl_scrollbar_set(&page->scrollbar,
                                    -visible_scroll,
                                    content_height,
                                    page->viewport_height,
                                    status_color(task->state));
    sv_dashboard_lvgl_detail_history_update_reading_marker(
        page,
        -visible_scroll);

    step_waiting_content_transition(page, now_ms);
    step_waiting_selection(page, now_ms, motion_visible);
    step_detail_motion_controllers(page, now_ms, motion_visible,
                                   periodic_budget, logical_budget,
                                   animated_budget);
    step_content_transition(page, now_ms);
}

void sv_dashboard_lvgl_detail_page_tick_motion(
    sv_dashboard_lvgl_detail_page_t *page,
    uint32_t now_ms,
    bool motion_visible,
    uint8_t periodic_budget,
    uint8_t logical_budget,
    uint8_t animated_budget)
{
    if(page == NULL || page->root == NULL) return;

    page->scroll_progress_q16 = sv_dashboard_motion_track_progress_q16(
        &page->scroll_motion, now_ms);
    if(page->scroll_motion.active) {
        int32_t visible_scroll = sv_dashboard_motion_track_sample(
            &page->scroll_motion, now_ms);
        lv_obj_set_y(page->track, visible_scroll);
        sv_dashboard_lvgl_scrollbar_set(
            &page->scrollbar,
            -visible_scroll,
            detail_content_height(page, page->surface),
            page->viewport_height,
            status_color(page->state));
    }
    sv_dashboard_lvgl_text_roll_step(&page->header_title_roll, now_ms);
    step_waiting_content_transition(page, now_ms);
    step_waiting_selection(page, now_ms, motion_visible);
    step_detail_motion_controllers(page, now_ms, motion_visible,
                                   periodic_budget, logical_budget,
                                   animated_budget);
    step_content_transition(page, now_ms);
}

bool sv_dashboard_lvgl_detail_page_bounds(
    const sv_dashboard_lvgl_detail_page_t *page,
    sv_detail_interaction_bounds_t *bounds)
{
    if(page == NULL || page->root == NULL || bounds == NULL) {
        return false;
    }
    int32_t main_height = page->surface ==
                          SV_DASHBOARD_LVGL_DETAIL_SURFACE_VOICE ?
        page->voice_content_height :
        page->main_content_height;
    int32_t main_viewport_height =
        page->state == SV_HOST_TASK_RUN ?
            SV_DASHBOARD_LVGL_DETAIL_LOADING_VIEWPORT_H :
            SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_H;
    int32_t question_scroll_max = detail_max_scroll(
        page->main_content_height, main_viewport_height);
    if(page->state == SV_HOST_TASK_INPUT ||
       page->state == SV_HOST_TASK_APPROVE) {
        int32_t option_focus_scroll =
            SV_DASHBOARD_LVGL_DETAIL_WAITING_OPTION_Y -
            SV_DASHBOARD_LVGL_DETAIL_WAITING_FOCUS_TOP;
        if(question_scroll_max > option_focus_scroll) {
            question_scroll_max = option_focus_scroll;
        }
    }
    *bounds = (sv_detail_interaction_bounds_t) {
        .document_enabled = page->document_initialized,
        .main_scroll_max = detail_max_scroll(main_height,
                                             main_viewport_height),
        .question_scroll_max = question_scroll_max,
        .history_scroll_max = detail_max_scroll(
            page->history_content_height,
            SV_DASHBOARD_LVGL_DETAIL_LOADING_VIEWPORT_H),
        .context_scroll_max = 0,
        .document_scroll_max = detail_max_scroll(
            page->document_content_height,
            page->viewport_height),
        .document_history_start =
            page->document_layout.y[SV_DASHBOARD_DETAIL_DOCUMENT_HISTORY],
        .document_main_start =
            page->document_layout.y[SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY],
        .document_context_start =
            page->document_layout.y[SV_DASHBOARD_DETAIL_DOCUMENT_CONTEXT],
        .document_voice_start =
            page->document_layout.y[SV_DASHBOARD_DETAIL_DOCUMENT_VOICE],
        .document_waiting_options_start =
            (page->state == SV_HOST_TASK_INPUT ||
             page->state == SV_HOST_TASK_APPROVE) ?
                page->document_layout.y[
                    SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY] +
                    SV_DASHBOARD_LVGL_DETAIL_WAITING_OPTION_Y -
                    SV_DASHBOARD_LVGL_DETAIL_WAITING_FOCUS_TOP : 0,
        .document_waiting_option_step =
            SV_DASHBOARD_LVGL_DETAIL_WAITING_OPTION_STEP,
        .document_has_history =
            page->document_layout.visible[
                SV_DASHBOARD_DETAIL_DOCUMENT_HISTORY],
        .document_has_context = false,
        .document_has_voice =
            page->document_layout.visible[
                SV_DASHBOARD_DETAIL_DOCUMENT_VOICE],
    };
    if(page->waiting_option_count) {
        bounds->document_waiting_options.count = page->waiting_option_count;
        int32_t first_y = lv_obj_get_y(page->waiting_option_container[0]);
        for(unsigned i = 0; i < page->waiting_option_count; ++i) {
            lv_obj_t *row = page->waiting_option_container[i];
            bounds->document_waiting_options.offsets[i] = lv_obj_get_y(row) - first_y;
            int32_t tail = lv_obj_get_height(row) - (page->viewport_height - SV_DASHBOARD_LVGL_DETAIL_WAITING_FOCUS_TOP);
            bounds->document_waiting_options.read_tail[i] = tail > 0 ? tail : 0;
        }
    }
    return true;
}

bool sv_dashboard_lvgl_detail_page_take_history_rebase(
    sv_dashboard_lvgl_detail_page_t *page,
    int32_t *out_delta_y)
{
    if(page == NULL || out_delta_y == NULL ||
       !page->history_rebase_pending) {
        return false;
    }
    *out_delta_y = page->pending_history_rebase_delta;
    page->pending_history_rebase_delta = 0;
    page->history_rebase_pending = false;
    return *out_delta_y != 0;
}
void sv_dashboard_lvgl_detail_page_play_host_handoff(
    sv_dashboard_lvgl_detail_page_t *page)
{
    if(page == NULL || page->root == NULL ||
       page->handoff_overlay == NULL) {
        return;
    }
    page->handoff_pending = true;
}


void sv_dashboard_lvgl_detail_page_reset(
    sv_dashboard_lvgl_detail_page_t *page)
{
    if(page == NULL) return;
    sv_dashboard_lvgl_text_roll_stop(&page->header_title_roll, 0U);
    sv_dashboard_lvgl_detail_section_header_set_activity(
        &page->working_section_header, false, false, false, 0U);
    page->scroll_y = 0;
    page->input_sequence_consumed = 0U;
    page->scroll_sequence_consumed = 0U;
    page->rebase_sequence_consumed = 0U;
    page->pending_history_rebase_delta = 0;
    page->history_rebase_pending = false;
    page->task_id = 0U;
    cancel_content_transition(page);
    cancel_waiting_content_transition(page);
    page->waiting_content_bound_id = 0U;
    page->waiting_content_target_id = 0U;
    page->waiting_transition_sequence_consumed = 0U;
    page->waiting_content_generation = 0U;
    page->retained_section_header_y =
        SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_Y;
    page->handoff_pending = false;
    page->handoff_active = false;
    page->surface = SV_DASHBOARD_LVGL_DETAIL_SURFACE_MAIN;
    page->document_initialized = false;
    sv_dashboard_lvgl_voice_panel_set_hidden(&page->voice, true);
    if(page->track != NULL) lv_obj_set_y(page->track, 0);
    sv_dashboard_motion_track_set(&page->scroll_motion, 0);
    reset_waiting_selection(page, 0U);
    page->logical_controller_count = 0U;
    page->periodic_controller_count = 0U;
    page->animated_node_count = 0U;
    sv_dashboard_lvgl_detail_page_settle_transition(page, false);
    if(page->handoff_overlay != NULL) {
        lv_obj_add_flag(page->handoff_overlay, LV_OBJ_FLAG_HIDDEN);
    }
}

void sv_dashboard_lvgl_detail_page_prepare_enter(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_dashboard_render_state_t *state)
{
    if(page == NULL || state == NULL) return;
    page->scroll_y = 0;
    page->input_sequence_consumed = state->detail_input_sequence;
    page->scroll_sequence_consumed = state->scroll_intent_sequence;
    page->rebase_sequence_consumed = state->detail_rebase_sequence;
    page->pending_history_rebase_delta = 0;
    page->history_rebase_pending = false;
    page->document_initialized = false;
    page->task_id = 0U;
    cancel_content_transition(page);
    cancel_waiting_content_transition(page);
    page->waiting_content_bound_id = 0U;
    page->waiting_content_target_id = 0U;
    if(page->track != NULL) lv_obj_set_y(page->track, 0);
    sv_dashboard_motion_track_set(&page->scroll_motion, 0);
    reset_waiting_selection(page, 0U);
}

void sv_dashboard_lvgl_detail_page_prepare_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    bool entering)
{
    if(page == NULL) return;
    if(page->config.reduced_motion) {
        sv_dashboard_lvgl_detail_page_settle_transition(page, entering);
        return;
    }
    sv_dashboard_lvgl_detail_page_present_transition(
        page,
        entering ? 0U : SV_DASHBOARD_LVGL_DETAIL_TRANSITION_TOTAL_MS,
        entering);
}

void sv_dashboard_lvgl_detail_page_present_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    uint32_t elapsed_ms,
    bool entering)
{
    if(page == NULL) return;
    if(page->config.reduced_motion) {
        sv_dashboard_lvgl_detail_page_settle_transition(page, entering);
        return;
    }
    if(elapsed_ms > SV_DASHBOARD_LVGL_DETAIL_TRANSITION_TOTAL_MS) {
        elapsed_ms = SV_DASHBOARD_LVGL_DETAIL_TRANSITION_TOTAL_MS;
    }

    page->presentation_active = entering ?
        elapsed_ms < SV_DASHBOARD_LVGL_DETAIL_TRANSITION_TOTAL_MS :
        elapsed_ms > 0U;
    page->presentation_entering = entering;
    page->presentation_progress_q16 = (uint16_t)(
        ((uint64_t)elapsed_ms * UINT16_MAX) /
        SV_DASHBOARD_LVGL_DETAIL_TRANSITION_TOTAL_MS);

    uint16_t title_progress = transition_element_progress(
        elapsed_ms,
        SV_DASHBOARD_MOTION_PAGE_DETAIL_TITLE_DELAY_MS);
    present_transition_root(page->header_root,
                            title_progress,
                            &page->title_root_translate_x,
                            &page->title_root_opa);

    for(uint8_t index = 0U;
        index < SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_COUNT;
        ++index) {
        uint32_t delay_ms = SV_DASHBOARD_MOTION_PAGE_DETAIL_BODY_DELAY_MS +
            (uint32_t)index *
                SV_DASHBOARD_MOTION_PAGE_DETAIL_BODY_STAGGER_MS;
        uint16_t body_progress = transition_element_progress(
            elapsed_ms, delay_ms);
        present_transition_root(
            transition_body_root(
                page, (sv_dashboard_lvgl_detail_transition_body_t)index),
            body_progress,
            &page->body_root_translate_x[index],
            &page->body_root_opa[index]);
    }
}

void sv_dashboard_lvgl_detail_page_settle_transition(
    sv_dashboard_lvgl_detail_page_t *page,
    bool detail_visible)
{
    if(page == NULL) return;
    uint16_t progress = detail_visible ? UINT16_MAX : 0U;
    page->presentation_active = false;
    page->presentation_entering = detail_visible;
    page->presentation_progress_q16 = progress;
    present_transition_root(page->header_root,
                            progress,
                            &page->title_root_translate_x,
                            &page->title_root_opa);
    for(uint8_t index = 0U;
        index < SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_COUNT;
        ++index) {
        present_transition_root(
            transition_body_root(
                page, (sv_dashboard_lvgl_detail_transition_body_t)index),
            progress,
            &page->body_root_translate_x[index],
            &page->body_root_opa[index]);
    }
}

void sv_dashboard_lvgl_detail_page_deactivate(
    sv_dashboard_lvgl_detail_page_t *page)
{
    if(page == NULL) return;
    sv_dashboard_lvgl_text_roll_stop(&page->header_title_roll, 0U);
    sv_dashboard_lvgl_detail_page_settle_transition(page, false);
    settle_waiting_selection(page);
    settle_waiting_content_transition(page, 0U);
    settle_content_transition(page, 0U);
    sv_dashboard_motion_track_set(&page->scroll_motion, page->scroll_y);
    if(page->track != NULL) lv_obj_set_y(page->track, page->scroll_y);
    page->task_id = 0U;
    page->waiting_content_bound_id = 0U;
    page->waiting_content_target_id = 0U;
    sv_dashboard_lvgl_detail_section_header_set_activity(
        &page->working_section_header, false, false, false, 0U);
    sv_dashboard_lvgl_status_glow_stop(&page->header_marker);
    page->logical_controller_count = 0U;
    page->periodic_controller_count = 0U;
    page->animated_node_count = 0U;
}

static void inspect_rect(const lv_obj_t *object,
                         sv_dashboard_lvgl_detail_rect_t *rect)
{
    if(rect == NULL) return;
    *rect = (sv_dashboard_lvgl_detail_rect_t) {0};
    if(object == NULL) return;
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    rect->x = area.x1;
    rect->y = area.y1;
    rect->width = lv_obj_get_width(object);
    rect->height = lv_obj_get_height(object);
}

bool sv_dashboard_lvgl_detail_page_inspect(
    const sv_dashboard_lvgl_detail_page_t *page,
    sv_dashboard_lvgl_detail_page_inspection_t *out_inspection)
{
    if(page == NULL || page->root == NULL || out_inspection == NULL) {
        return false;
    }
    memset(out_inspection, 0, sizeof(*out_inspection));
    out_inspection->surface = page->surface;
    out_inspection->handoff_active = page->handoff_active;
    out_inspection->waiting_selection_active =
        page->waiting_selection_motion.active;
    out_inspection->waiting_content_active =
        page->waiting_content_phase != SV_DASHBOARD_WAITING_CONTENT_STABLE;
    out_inspection->content_transition_active =
        page->content_phase != SV_DASHBOARD_DETAIL_CONTENT_STABLE;
    out_inspection->presentation_active = page->presentation_active;
    out_inspection->presentation_entering = page->presentation_entering;
    out_inspection->root_x = lv_obj_get_x(page->root);
    out_inspection->track_y = page->track != NULL ?
        lv_obj_get_y(page->track) : 0;
    out_inspection->scrollbar_thumb_y = page->scrollbar.thumb != NULL ?
        lv_obj_get_y(page->scrollbar.thumb) : 0;
    out_inspection->scrollbar_thumb_height =
        page->scrollbar.thumb != NULL ?
            lv_obj_get_height(page->scrollbar.thumb) : 0;
    out_inspection->waiting_selection_y =
        page->waiting_selection_initialized ?
            lv_obj_get_y(page->waiting_option_glow[
                page->waiting_selected_option_index].root) : 0;
    out_inspection->waiting_selection_target_y =
        page->waiting_selection_motion.to;
    out_inspection->waiting_content_y = page->waiting_content_y;
    out_inspection->waiting_content_direction =
        page->waiting_content_direction;
    out_inspection->waiting_content_opa = page->waiting_content_opa;
    out_inspection->history_active_index =
        page->history_timeline.active_index;
    out_inspection->scroll_progress_q16 = page->scroll_progress_q16;
    out_inspection->waiting_selection_progress_q16 =
        page->waiting_selection_progress_q16;
    out_inspection->presentation_progress_q16 =
        page->presentation_progress_q16;
    out_inspection->title_root_translate_x =
        page->title_root_translate_x;
    out_inspection->title_root_opa = page->title_root_opa;
    for(uint8_t index = 0U;
        index < SV_DASHBOARD_LVGL_DETAIL_TRANSITION_BODY_COUNT;
        ++index) {
        out_inspection->body_root_translate_x[index] =
            page->body_root_translate_x[index];
        out_inspection->body_root_opa[index] =
            page->body_root_opa[index];
    }
    out_inspection->waiting_selected_option_id =
        page->waiting_selected_option_id;
    out_inspection->waiting_content_bound_id =
        page->waiting_content_bound_id;
    out_inspection->waiting_content_target_id =
        page->waiting_content_target_id;
    out_inspection->waiting_content_generation =
        page->waiting_content_generation;
    out_inspection->waiting_content_phase = page->waiting_content_phase;
    out_inspection->content_transition_phase = page->content_phase;
    out_inspection->waiting_selected_option_index =
        page->waiting_selected_option_index;
    out_inspection->activity_dot_count =
        sv_dashboard_lvgl_detail_section_header_activity_count(
            &page->working_section_header);
    out_inspection->logical_controller_count =
        page->logical_controller_count;
    out_inspection->periodic_controller_count =
        page->periodic_controller_count;
    out_inspection->animated_node_count = page->animated_node_count;
    inspect_rect(page->header_title, &out_inspection->header_title);
    const sv_dashboard_lvgl_detail_section_header_t *primary_header =
        &page->working_section_header;
    inspect_rect(primary_header->title, &out_inspection->status);
    inspect_rect(page->history_section_header.root,
                 &out_inspection->scroll_section_header);
    inspect_rect(page->history_section_header.meta,
                 &out_inspection->scroll_section_meta);
    inspect_rect(page->scrollbar.root, &out_inspection->scrollbar);
    inspect_rect(page->header_marker.root, &out_inspection->header_marker);
    inspect_rect(page->viewport, &out_inspection->viewport);
    inspect_rect(page->history_timeline.root,
                 &out_inspection->history_timeline);
    inspect_rect(page->history_timeline.marker[0],
                 &out_inspection->history_marker);
    inspect_rect(page->history_timeline.line[0],
                 &out_inspection->history_line);
    inspect_rect(page->history_timeline.label[0],
                 &out_inspection->history_label);
    return true;
}


lv_obj_t *sv_dashboard_lvgl_detail_page_root(
    const sv_dashboard_lvgl_detail_page_t *page)
{
    return page != NULL ? page->root : NULL;
}

void sv_dashboard_lvgl_detail_page_stop_animations(
    sv_dashboard_lvgl_detail_page_t *page)
{
    if(page == NULL) return;
    sv_dashboard_lvgl_text_roll_stop(&page->header_title_roll, 0U);
    sv_dashboard_lvgl_detail_page_settle_transition(
        page, page->presentation_entering);
    sv_dashboard_lvgl_detail_section_header_set_activity(
        &page->working_section_header, false, false, false, 0U);
    sv_dashboard_lvgl_status_glow_stop(&page->header_marker);
    sv_dashboard_motion_track_set(&page->scroll_motion, page->scroll_y);
    if(page->track != NULL) lv_obj_set_y(page->track, page->scroll_y);
    settle_waiting_selection(page);
    settle_waiting_content_transition(page, 0U);
    settle_content_transition(page, 0U);
    page->handoff_pending = false;
    page->handoff_active = false;
    page->logical_controller_count = 0U;
    page->periodic_controller_count = 0U;
    page->animated_node_count = 0U;
    if(page->handoff_overlay != NULL) {
        lv_obj_add_flag(page->handoff_overlay, LV_OBJ_FLAG_HIDDEN);
    }
}

void sv_dashboard_lvgl_detail_page_deinit(
    sv_dashboard_lvgl_detail_page_t *page)
{
    if(page == NULL) return;
    sv_dashboard_lvgl_detail_page_stop_animations(page);
    sv_dashboard_lvgl_text_roll_deinit(&page->header_title_roll);
    sv_dashboard_lvgl_detail_section_header_deinit(
        &page->fixed_section_header);
    sv_dashboard_lvgl_detail_section_header_deinit(
        &page->working_section_header);
    sv_dashboard_lvgl_detail_section_header_deinit(
        &page->history_section_header);
    sv_dashboard_lvgl_detail_section_header_deinit(
        &page->context_section_header);
    if(page->root != NULL) lv_obj_delete(page->root);
    memset(page, 0, sizeof(*page));
}
