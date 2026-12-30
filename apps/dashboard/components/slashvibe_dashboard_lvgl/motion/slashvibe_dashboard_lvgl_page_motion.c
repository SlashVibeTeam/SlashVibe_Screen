#include "slashvibe_dashboard_lvgl_page_motion.h"

#include <string.h>
#include "../internal/slashvibe_dashboard_lvgl_internal.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"

/* Q16 De Casteljau + Bounded binary search inverse x, with tolerance (.2,.8,.2,1), independent of floating-point operations. */
static uint32_t mix(uint32_t a, uint32_t b, uint32_t t)
{
    return a + (b - a) * t / UINT16_MAX;
}

static uint32_t bezier(uint32_t t, uint32_t p1, uint32_t p2)
{
    uint32_t a = mix(0, p1, t), b = mix(p1, p2, t), c = mix(p2, UINT16_MAX, t);
    return mix(mix(a, b, t), mix(b, c, t), t);
}

static uint16_t css_ease(uint32_t elapsed, uint32_t duration)
{
    if(elapsed >= duration) return UINT16_MAX;
    uint32_t x = elapsed * UINT16_MAX / duration, low = 0, high = UINT16_MAX;
    for(unsigned i = 0; i < 14; ++i) {
        uint32_t t = (low + high) / 2;
        if(bezier(t, 13107, 13107) < x) low = t; else high = t;
    }
    return (uint16_t)bezier((low + high) / 2, 52428, UINT16_MAX);
}

static void node(sv_dashboard_page_motion_t *m, lv_obj_t *obj, int32_t phase, bool translate)
{
    if(obj == NULL) return;
    lv_opa_t opacity = (lv_opa_t)(phase * 255 / 65535);
    int32_t x = translate ? 28 - 28*phase/65535 : 0;
    bool changed = false;
    if(lv_obj_get_style_opa(obj, 0) != opacity) {
        lv_obj_set_style_opa(obj, opacity, 0);
        changed = true;
    }
    if(lv_obj_get_style_translate_x(obj, 0) != x) {
        lv_obj_set_style_translate_x(obj, x, 0);
        changed = true;
    }
    if(changed) m->animated_nodes++;
}

/* Only fill the blank height within the visible area. Ensure that the original core can reach the Primary origin; no changes are required.
 * Only the text, font, or order of History/Primary/Voice should be translated. */
static void resize_primary_document(sv_dashboard_lvgl_detail_page_t *p, int32_t height)
{
    p->main_content_height = height;
    /* Newlines only change the primary height; all sections of the shared document are preserved, along with their relative order. */
    const unsigned primary = SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY;
    int32_t delta = p->main_content_height - p->document_layout.height[primary];
    lv_obj_t *roots[SV_DASHBOARD_DETAIL_DOCUMENT_SECTION_COUNT] = {
        [SV_DASHBOARD_DETAIL_DOCUMENT_HISTORY] = p->history_content,
        [SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY] = p->main_content,
        [SV_DASHBOARD_DETAIL_DOCUMENT_CONTEXT] = p->context_content,
        [SV_DASHBOARD_DETAIL_DOCUMENT_VOICE] = p->voice.root,
    };
    for(unsigned i = 0; i < SV_DASHBOARD_DETAIL_DOCUMENT_SECTION_COUNT; ++i) {
        if(p->document_layout.visible[i] &&
           p->document_layout.y[i] > p->document_layout.y[primary]) {
            p->document_layout.y[i] += delta;
            lv_obj_set_y(roots[i], p->document_layout.y[i]);
        }
    }
    p->document_layout.height[primary] = p->main_content_height;
    p->document_layout.content_height += delta;
    p->document_content_height = p->document_layout.content_height;
    lv_obj_set_height(p->main_content, p->main_content_height);
    lv_obj_set_height(p->track, p->document_content_height);
}

void sv_dashboard_page_motion_present(sv_dashboard_page_motion_t *m,
                             sv_dashboard_lvgl_t *r,
                             const sv_dashboard_render_state_t *state,
                             uint32_t now)
{
    if(m == NULL || !m->enabled || r == NULL) return;
    if(state != NULL) {
        m->suspended = false;
        m->document_enabled = state->detail_interaction.document_enabled;
        m->scroll_continuous = state->detail_scroll_continuous;
        m->document_scroll_y = state->detail_interaction.document_scroll_y;
        /* While the Mac owns the joystick, no Waiting row has local focus. */
        const bool local_options =
            state->detail_interaction.waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
            !state->detail_interaction.host_session_active;
        m->requested_selection = local_options ?
            state->detail_interaction.selected_option_index : UINT8_MAX;
    }
    m->animated_nodes = 0;
    if(m->suspended) return;
    if(r->page != SV_DASHBOARD_CORE_PAGE_LIST && r->page != SV_DASHBOARD_CORE_PAGE_DETAIL) {
        m->initialized = false;
        m->transition_active = false;
        m->selection_active = false;
        sv_dashboard_motion_track_set(&m->scroll, m->scroll_target);
        return;
    }
    bool detail = r->page == SV_DASHBOARD_CORE_PAGE_DETAIL;
    /* The height of the token column is shared across all pages. Switching to a different page or recording does not change the top boundary. */
    lv_obj_set_height(r->mission_board.header_scrim, SV_DASHBOARD_LVGL_HEADER_H);
    if(!m->initialized) {
        memset(m->value, 0, sizeof(m->value));
        m->value[0] = m->value[1] = UINT16_MAX;
        m->detail = false;
        m->initialized = true;
        m->duration_ms = 0;
        m->scroll_target = 0;
        m->selected_index = UINT8_MAX;
        sv_dashboard_motion_track_set(&m->scroll, 0);
    }
    bool page_changed = detail != m->detail;
    bool was_transition_active = m->transition_active;
    if(page_changed) {
        bool reversing_exit = detail && m->transition_active;
        memcpy(m->from, m->value, sizeof(m->from));
        m->detail = detail;
        m->started_ms = now;
        m->duration_ms = r->config.reduced_motion ? 0 :
            (detail ? SV_DASHBOARD_MOTION_DETAIL_ENTER_MS : SV_DASHBOARD_MOTION_DETAIL_EXIT_MS);
        memcpy(m->selection_from, m->selection_value, sizeof(m->selection_from));
        m->selection_started_ms = now;
        if(detail) {
            /* The old details remain visible until the return is completed; the transition continues from the actual frame to the new target.
             * Avoid having the History section jump back to the Primary section in the first frame of the reverse pagination. */
            m->scroll_target = reversing_exit ? m->presented_scroll_y :
                -r->detail.document_layout.y[SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY];
            sv_dashboard_motion_track_set(&m->scroll, m->scroll_target);
        } else {
            /* Back cannot skip the unfinished scrolling to the target; it cannot exit and freeze the previous frame. */
            m->scroll_target = m->presented_scroll_y;
            sv_dashboard_motion_track_set(&m->scroll, m->scroll_target);
        }
    }
    uint32_t elapsed = now - m->started_ms;
    /* The entry is compressed proportionally according to the original 785 unit layout, including each group of delay, displacement, and duration.
     * Do not truncate content that has not yet finished at 400ms. The original 410ms rhythm should be preserved. */
    uint32_t group_elapsed = detail ?
        (elapsed >= SV_DASHBOARD_MOTION_DETAIL_ENTER_MS ? 785U :
         elapsed * 785U / SV_DASHBOARD_MOTION_DETAIL_ENTER_MS) : elapsed;
    for(unsigned i = 0; i < 10; ++i) {
        uint32_t delay = 0, duration = 320;
        if(!detail) {
            /* When returning, the details should be removed completely, and the list should be restored later, to avoid moving items item by item on two pages at the same time. */
            delay = i < 2 ? 110 : 0;
            duration = i == 0 ? 300 : 250;
        } else if(i < 2) { delay = 110; duration = i == 0 ? 300 : 250; }
        else if(i == 2) { delay = 110; duration = 250; }
        else if(i == 9) { delay = 310; duration = 300; }
        else { delay = 190 + (i-3)*55; }
        int32_t target = (i < 2 ? !detail : detail) ? UINT16_MAX : 0;
        uint16_t phase = (m->force_settle || m->duration_ms == 0) ? UINT16_MAX :
            group_elapsed <= delay ? 0 : css_ease(group_elapsed-delay, duration);
        m->value[i] = sv_dashboard_motion_lerp(m->from[i], target, phase);
    }
    m->transition_active = !m->force_settle && elapsed < m->duration_ms;
    /* List tracks, metric layers, and selection boxes share three reserved nodes. */
    if(m->transition_active) m->animated_nodes += 3;
    if(!detail && !m->transition_active) {
        m->selection_active = false;
        sv_dashboard_lvgl_mission_board_page_settle_transition(&r->mission_board, true);
        lv_obj_add_flag(r->detail_cover, LV_OBJ_FLAG_HIDDEN);
        if(was_transition_active || page_changed) {
            sv_dashboard_lvgl_detail_page_deactivate(&r->detail);
        }
        return;
    }
    lv_obj_clear_flag(r->detail_cover, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(r->detail.root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_x(r->detail_cover, 0);
    lv_obj_set_x(r->detail.root, 0);
    if(lv_obj_get_style_bg_opa(r->detail.root, 0) != LV_OPA_TRANSP)
        lv_obj_set_style_bg_opa(r->detail.root, LV_OPA_TRANSP, 0);
    if(lv_obj_get_style_bg_opa(r->detail.header_root, 0) != LV_OPA_TRANSP)
        lv_obj_set_style_bg_opa(r->detail.header_root, LV_OPA_TRANSP, 0);
    for(uint32_t i = 0; i < lv_obj_get_child_count(r->detail.root); ++i) {
        lv_obj_t *child = lv_obj_get_child(r->detail.root, i);
        if(lv_obj_get_height(child) == 1 && lv_obj_get_style_opa(child, 0) != LV_OPA_TRANSP)
            lv_obj_set_style_opa(child, LV_OPA_TRANSP, 0);
    }
    int32_t bump = detail && group_elapsed < 220 ?
        (group_elapsed <= 110 ? group_elapsed*10/110 : (220-group_elapsed)*10/110) : 0;
    sv_dashboard_lvgl_mission_board_page_present_transition(&r->mission_board,
        bump, -80 + 80*m->value[0]/65535,
        m->value[0]*255/65535, m->value[1]*255/65535, m->value[0]*255/65535);
    /* The shared renderer is responsible for semantics and data, with the preview being applied at the end of the same UI frame. */
    sv_dashboard_lvgl_detail_page_settle_transition(&r->detail, true);
    node(m, r->detail.header_root, m->value[2], true);
    /* All states reuse the same grouping rhythm. The parent document remains stationary, with each content group being distinct.
     * Fade in from the right side at 28px; no longer allow non-Waiting states to move the main content completely. */
    node(m, r->detail.main_content, UINT16_MAX, false);
    node(m, r->detail.history_content, UINT16_MAX, false);
    node(m, r->detail.context_content, UINT16_MAX, false);
    node(m, r->detail.fixed_section_header.root, m->value[3], true);
    node(m, r->detail.working_section_header.root, m->value[3], true);
    node(m, r->detail.history_section_header.root, m->value[3], true);
    node(m, r->detail.context_section_header.root, m->value[3], true);
    node(m, r->detail.main_steps.root, m->value[4], true);
    node(m, r->detail.history_timeline.root, m->value[4], true);
    node(m, r->detail.history_empty, m->value[4], true);
    node(m, r->detail.context, m->value[4], true);
    node(m, r->detail.voice.root, m->value[4], true);
    node(m, r->detail.current_step, m->value[5], true);
    node(m, r->detail.current_marker, m->value[5], true);
    node(m, r->detail.current_spinner, m->value[5], true);
    node(m, r->detail.content_divider, m->value[5], true);
    node(m, r->detail.body, m->value[6], true);
#ifdef SV_DETAIL_MARKDOWN_ENABLE
    /* After the Markdown text is replaced, the entire reply subtree still belongs to the same entry/exit group. */
    node(m, sv_md_view_object(r->detail.markdown_body), m->value[6], true);
#endif
    /* Leave the shared text layout unchanged when no options are selected. Applying the empty option layout will shorten the document, resulting in Primary
     * The origin point is beyond the maximum scrolling range, and the title is sandwiched in the middle of the viewport. */
    bool waiting =
        (r->detail.state == SV_HOST_TASK_INPUT || r->detail.state == SV_HOST_TASK_APPROVE) &&
        r->detail.waiting_content_bound_id != 0U &&
        r->detail.waiting_rendered_option_count >= SV_HOST_MIN_WAITING_OPTIONS;
    if(!waiting) {
        m->selection_active = false;
        m->waiting_id = 0U;
    }
    if(!waiting && r->detail.main_content_height < r->detail.viewport_height) {
        resize_primary_document(&r->detail, r->detail.viewport_height);
    }
    if(waiting) {
        if(m->waiting_id != r->detail.waiting_content_bound_id) {
            m->waiting_id = r->detail.waiting_content_bound_id;
            m->selected_index = UINT8_MAX;
            memset(m->selection_from, 0, sizeof(m->selection_from));
            memset(m->selection_value, 0, sizeof(m->selection_value));
        }
        const uint8_t option_count = r->detail.waiting_rendered_option_count;
        node(m, r->detail.waiting_question, m->value[4], true);
        if(r->detail.waiting_has_done) {
            node(m, r->detail.waiting_done, m->value[8], true);
        }
        bool waiting_swap_pending = r->detail.waiting_content_phase == SV_DASHBOARD_WAITING_CONTENT_HOLD ||
                                    r->detail.waiting_content_phase == SV_DASHBOARD_WAITING_CONTENT_EXIT;
        uint8_t selected = detail && !waiting_swap_pending ?
            m->requested_selection : m->selected_index;
        if(selected != m->selected_index) {
            for(unsigned i = 0; i < SV_HOST_MAX_WAITING_ROWS; ++i) {
                m->selection_from[i] = m->selected_index == UINT8_MAX ?
                    (i == selected ? UINT16_MAX : 0) : m->selection_value[i];
            }
            m->selected_index = selected;
            m->selection_started_ms = now;
        }
        /* Same as the list: New options continue from the current highlighted weight, and old targets are not reissued. */
        uint32_t selection_elapsed = now - m->selection_started_ms;
        uint16_t selection_phase = (m->force_settle || r->config.reduced_motion ||
            selection_elapsed >= SV_DASHBOARD_MOTION_WAITING_SELECTION_MS) ? UINT16_MAX :
            sv_dashboard_motion_ease_q16(SV_DASHBOARD_MOTION_EASE_FOLLOW,
                (uint16_t)((uint64_t)selection_elapsed * UINT16_MAX /
                           SV_DASHBOARD_MOTION_WAITING_SELECTION_MS));
        m->selection_progress_q16 = selection_phase;
        bool selection_changed = false;
        for(uint8_t i = 0; i < option_count; ++i) {
            if(m->selection_from[i] != (i == selected ? UINT16_MAX : 0)) selection_changed = true;
        }
        m->selection_active = detail && selection_changed && selection_phase != UINT16_MAX;
        for(uint8_t i = 0; i < option_count && i < SV_HOST_MAX_WAITING_ROWS; ++i) {
            unsigned group = 5 + (i < 3 ? i : 3);
            node(m, r->detail.waiting_option_container[i], m->value[group], true);
            if(detail) {
                m->selection_value[i] = sv_dashboard_motion_lerp(m->selection_from[i],
                    i == selected ? UINT16_MAX : 0, selection_phase);
            }
            sv_dashboard_lvgl_selection_glow_set_selected_at(&r->detail.waiting_option_glow[i],
                m->selection_value[i] > 0, now);
            int32_t opacity = (int32_t)((int64_t)m->value[group] * m->selection_value[i] / 65535);
            node(m, r->detail.waiting_option_glow[i].root, opacity, false);
            int32_t x = 28 - 28*m->value[group]/65535;
            if(lv_obj_get_style_translate_x(r->detail.waiting_option_glow[i].root, 0) != x)
                lv_obj_set_style_translate_x(r->detail.waiting_option_glow[i].root, x, 0);
        }
    }
    /* The scrolling timeline also covers all states and histories; the target still originates from the original core document coordinates. */
    int32_t target_scroll = detail ?
        (m->document_enabled ?
            -m->document_scroll_y :
            -r->detail.document_layout.y[SV_DASHBOARD_DETAIL_DOCUMENT_PRIMARY]) :
        m->scroll_target;
    int32_t max_scroll = r->detail.document_content_height - r->detail.viewport_height;
    if(max_scroll < 0) max_scroll = 0;
    if(target_scroll > 0) target_scroll = 0;
    if(target_scroll < -max_scroll) target_scroll = -max_scroll;
    r->detail.scroll_y = target_scroll;
    sv_dashboard_motion_track_set(&r->detail.scroll_motion, target_scroll);
    if(target_scroll != m->scroll_target) {
        int32_t current = sv_dashboard_motion_track_sample(&m->scroll, now);
        m->scroll_target = target_scroll;
        if(m->scroll_continuous) {
            /* The long push is measured by time and no more stacking of scrolls and creeps. */
            sv_dashboard_motion_track_set(&m->scroll, m->scroll_target);
        } else {
            /* The short push completes the fixed step independently; the initial and final slow movements retain visible intermediate frames. */
            sv_dashboard_motion_track_retarget(&m->scroll, current, m->scroll_target,
                now, SV_DASHBOARD_MOTION_DETAIL_STEP_MS, SV_DASHBOARD_MOTION_EASE_IN_OUT,
                r->config.reduced_motion);
        }
    }
    if(m->scroll.active) m->animated_nodes += 2; /* Document track and thumb */
    int32_t y = sv_dashboard_motion_track_sample(&m->scroll, now);
    lv_obj_set_y(r->detail.track, y);
    sv_dashboard_lvgl_scrollbar_set(&r->detail.scrollbar, -y,
        r->detail.document_content_height, r->detail.viewport_height,
        lv_color_hex(sv_dashboard_lvgl_task_marker_color_rgb(r->detail.state)));
    if(!detail) {
        lv_obj_set_y(r->detail.track, m->presented_scroll_y);
        lv_obj_set_y(r->detail.scrollbar.thumb, m->presented_thumb_y);
        lv_obj_set_height(r->detail.scrollbar.thumb, m->presented_thumb_height);
    } else {
        /* The coordinate of set_y can only be read after the layout is completed. Saving will actually save the frame that will be presented. */
        lv_obj_update_layout(r->detail.track);
        m->presented_scroll_y = lv_obj_get_y(r->detail.track);
        m->presented_thumb_y = lv_obj_get_y(r->detail.scrollbar.thumb);
        m->presented_thumb_height = lv_obj_get_height(r->detail.scrollbar.thumb);
    }
    node(m, r->detail.scrollbar.root, m->value[9], false);
}

uint8_t sv_dashboard_page_motion_controllers(const sv_dashboard_page_motion_t *m)
{
    if(m == NULL || !m->enabled || m->suspended) return 0;
    return m->transition_active + m->scroll.active + m->selection_active;
}

void sv_dashboard_page_motion_stop(sv_dashboard_page_motion_t *m,
                                   sv_dashboard_lvgl_t *r, uint32_t now_ms)
{
    if(m == NULL || !m->enabled || r == NULL) return;
    m->suspended = false;
    m->force_settle = true;
    sv_dashboard_motion_track_set(&m->scroll, m->scroll_target);
    sv_dashboard_page_motion_present(m, r, NULL, now_ms);
    m->force_settle = false;
    m->duration_ms = 0;
    memcpy(m->from, m->value, sizeof(m->from));
    memcpy(m->selection_from, m->selection_value, sizeof(m->selection_from));
    m->selection_started_ms = now_ms - SV_DASHBOARD_MOTION_WAITING_SELECTION_MS;
    m->transition_active = false;
    m->selection_active = false;
    m->suspended = true;
}
