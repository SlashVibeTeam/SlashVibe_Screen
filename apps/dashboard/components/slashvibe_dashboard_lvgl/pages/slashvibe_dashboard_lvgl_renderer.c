#include "slashvibe_dashboard_lvgl.h"

/* Public facade over the private retained renderer state and page modules. */

#include <stdalign.h>

#include "../internal/slashvibe_dashboard_lvgl_internal.h"
#include "slashvibe_dashboard_lvgl_inspection.h"

#include <stddef.h>
#include <string.h>

#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"

static void park_overlay_page(lv_obj_t *cover, lv_obj_t *content);
static void invalidate_page_reveal(sv_dashboard_lvgl_t *renderer,
                                   int32_t previous_clip_x,
                                   int32_t clip_x);
static void settle_page_choreography(sv_dashboard_lvgl_t *renderer,
                                     bool detail_visible);
static void finish_page_choreography(sv_dashboard_lvgl_t *renderer,
                                     bool detail_visible);

static lv_obj_t *plain_object(lv_obj_t *parent)
{
    lv_obj_t *object = sv_lvgl_create(
        parent, SV_LVGL_CREATE_OBJECT);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

static void style_root(lv_obj_t *root)
{
    lv_obj_set_size(root,
                    SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_SCREEN_H);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root,
                              lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN),
                              0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
}

static lv_obj_t *create_page_cover(lv_obj_t *parent)
{
    lv_obj_t *cover = plain_object(parent);
    if(cover == NULL) return NULL;
    lv_obj_set_pos(cover, SV_DASHBOARD_LVGL_SCREEN_W, 0);
    lv_obj_set_size(cover,
                    SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_SCREEN_H);
    lv_obj_set_style_bg_opa(cover, LV_OPA_TRANSP, 0);
    /* The cover is the moving reveal window.  Its child counter-translates
     * by at most 32 px, so allowing overflow would leave the full page drawn
     * while only the transparent parent moves. */
    lv_obj_clear_flag(cover, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_add_flag(cover, LV_OBJ_FLAG_HIDDEN);
    return cover;
}
static bool create_diagnostics_page(sv_dashboard_lvgl_t *renderer)
{
    return sv_dashboard_lvgl_diagnostics_page_create(
        &renderer->diagnostics,
        renderer->diagnostics_cover,
        renderer->config.fonts.detail_title,
        renderer->config.fonts.title,
        renderer->config.fonts.provider_value);
}

static void handle_key(lv_event_t *event)
{
    if(event == NULL || lv_event_get_code(event) != LV_EVENT_KEY) return;
    (void)sv_dashboard_lvgl_handle_key(lv_event_get_user_data(event),
                                      lv_event_get_key(event));
}

bool sv_dashboard_lvgl_internal_is_initialized(
    const sv_dashboard_lvgl_t *renderer)
{
    return renderer != NULL && renderer->initialized;
}

sv_dashboard_core_page_t sv_dashboard_lvgl_internal_page(
    const sv_dashboard_lvgl_t *renderer)
{
    return renderer != NULL ? renderer->page : SV_DASHBOARD_CORE_PAGE_COUNT;
}

void sv_dashboard_lvgl_internal_emit_input(
    sv_dashboard_lvgl_t *renderer,
    sv_dashboard_local_input_t input)
{
    if(renderer == NULL || renderer->config.input_cb == NULL) return;
    renderer->config.input_cb(input, renderer->config.input_user_data);
}

size_t sv_dashboard_lvgl_storage_size(void)
{
    return sizeof(sv_dashboard_lvgl_t);
}

size_t sv_dashboard_lvgl_storage_alignment(void)
{
    return alignof(sv_dashboard_lvgl_t);
}

static void cancel_renderer_animations(sv_dashboard_lvgl_t *renderer)
{
    if(renderer == NULL) return;

    const bool detail_visible =
        renderer->page == SV_DASHBOARD_CORE_PAGE_DETAIL;
    if(renderer->page_choreography !=
       SV_DASHBOARD_PAGE_CHOREOGRAPHY_NONE) {
        finish_page_choreography(renderer, detail_visible);
    } else {
        const bool transition_active = renderer->transition_root != NULL ||
            renderer->page_clip_motion.active || renderer->page_motion.active;
        if(transition_active) {
            const int32_t final_clip_x = renderer->transition_exiting ?
                SV_DASHBOARD_LVGL_SCREEN_W : 0;
            const int32_t final_child_x = renderer->transition_exiting ?
                SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX : 0;
            sv_dashboard_motion_track_set(
                &renderer->page_clip_motion, final_clip_x);
            sv_dashboard_motion_track_set(
                &renderer->page_motion, final_child_x);
            renderer->page_clip_x = final_clip_x;
            renderer->page_child_x = final_child_x;
            if(renderer->transition_exiting) {
                park_overlay_page(renderer->transition_root,
                                  renderer->transition_content);
            } else if(renderer->transition_root != NULL &&
                      renderer->transition_content != NULL) {
                lv_obj_clear_flag(renderer->transition_root,
                                  LV_OBJ_FLAG_HIDDEN);
                lv_obj_set_x(renderer->transition_root, 0);
                lv_obj_set_x(renderer->transition_content, 0);
            }
            renderer->transition_root = NULL;
            renderer->transition_content = NULL;
            renderer->transition_exiting = false;
        }
        settle_page_choreography(renderer, detail_visible);
    }
    sv_dashboard_lvgl_mission_board_page_stop_animations(
        &renderer->mission_board);
    sv_dashboard_lvgl_detail_page_stop_animations(&renderer->detail);
    sv_dashboard_page_motion_stop(&renderer->staggered_motion, renderer, renderer->now_ms);
    renderer->logical_controller_count = 0U;
    renderer->periodic_controller_count = 0U;
    renderer->animated_node_count = 0U;
}

void sv_dashboard_lvgl_stop_animations(sv_dashboard_lvgl_t *renderer)
{
    if(renderer == NULL || !renderer->initialized) return;
    cancel_renderer_animations(renderer);
}

void sv_dashboard_lvgl_deinit(sv_dashboard_lvgl_t **renderer_ptr)
{
    if(renderer_ptr == NULL || *renderer_ptr == NULL) return;

    sv_dashboard_lvgl_t *renderer = *renderer_ptr;
    *renderer_ptr = NULL;
    cancel_renderer_animations(renderer);
    sv_dashboard_lvgl_mission_board_page_deinit(&renderer->mission_board);
    sv_dashboard_lvgl_detail_page_deinit(&renderer->detail);
    sv_dashboard_lvgl_diagnostics_page_deinit(&renderer->diagnostics);
    if(renderer->root != NULL) {
        lv_obj_delete(renderer->root);
        renderer->root = NULL;
    }
    memset(renderer, 0, sizeof(*renderer));
}

bool sv_dashboard_lvgl_init(sv_dashboard_lvgl_t **out_renderer,
                            void *storage,
                            size_t storage_size,
                            lv_obj_t *parent,
                            const sv_dashboard_lvgl_config_t *config)
{
    if(out_renderer == NULL) return false;
    *out_renderer = NULL;
    if(storage == NULL || parent == NULL ||
       storage_size < sv_dashboard_lvgl_storage_size() ||
       ((uintptr_t)storage % sv_dashboard_lvgl_storage_alignment()) != 0U) {
        return false;
    }

    sv_dashboard_lvgl_t *renderer = storage;
    memset(renderer, 0, sizeof(*renderer));
    if(config != NULL) renderer->config = *config;

    renderer->root = plain_object(parent);
    if(renderer->root == NULL) return false;
    style_root(renderer->root);
    lv_obj_add_flag(renderer->root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(renderer->root, handle_key, LV_EVENT_KEY, renderer);
    sv_dashboard_lvgl_mission_board_page_config_t mission_config = {
        .provider = renderer->config.fonts.provider,
        .provider_value = renderer->config.fonts.provider_value,
        .provider_badge = renderer->config.fonts.provider_badge,
        .provider_metric = renderer->config.fonts.provider_metric,
        .provider_support = renderer->config.fonts.detail_meta,
        .token_value = renderer->config.fonts.token_value,
        .token_value_medium = renderer->config.fonts.token_value_medium,
        .token_value_small = renderer->config.fonts.token_value_small,
        .status = renderer->config.fonts.status,
        .title = renderer->config.fonts.title,
        .title_selected = renderer->config.fonts.title_selected,
        .empty = renderer->config.fonts.title,
        .detail_body = renderer->config.fonts.detail_body,
        .breathing = renderer->config.status_breathing_profile,
        .selection_glow = renderer->config.selection_glow_profile,
        .reduced_motion = renderer->config.reduced_motion,
        .intro_enabled = true,
    };
    if(!sv_dashboard_lvgl_mission_board_page_create(
           &renderer->mission_board, renderer->root, &mission_config)) {
        sv_dashboard_lvgl_deinit(&renderer);
        return false;
    }
    renderer->detail_cover = create_page_cover(renderer->root);
    renderer->diagnostics_cover = create_page_cover(renderer->root);
    if(renderer->detail_cover == NULL || renderer->diagnostics_cover == NULL) {
        sv_dashboard_lvgl_deinit(&renderer);
        return false;
    }
    sv_dashboard_lvgl_detail_page_config_t detail_config = {
        .markdown_fonts = renderer->config.markdown_fonts,
        .title = renderer->config.fonts.detail_title,
        .header = renderer->config.fonts.detail_header,
        .status = renderer->config.fonts.detail_status,
        .meta = renderer->config.fonts.detail_meta,
        .body = renderer->config.fonts.detail_body,
        .step = renderer->config.fonts.detail_step,
        .current_step = renderer->config.fonts.detail_current_step,
        .output = renderer->config.fonts.detail_output,
        .history_meta = renderer->config.fonts.detail_history_meta,
        .history_body = renderer->config.fonts.detail_history_body,
        .breathing = renderer->config.status_breathing_profile,
        .selection_glow = renderer->config.selection_glow_profile,
        .reduced_motion = renderer->config.reduced_motion,
        .staggered_page_motion = renderer->config.staggered_page_motion,
    };
    if(!sv_dashboard_lvgl_detail_page_create(
           &renderer->detail, renderer->detail_cover, &detail_config) ||
       !create_diagnostics_page(renderer)) {
        sv_dashboard_lvgl_deinit(&renderer);
        return false;
    }
    lv_obj_set_x(sv_dashboard_lvgl_detail_page_root(&renderer->detail),
                 SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX -
                     SV_DASHBOARD_LVGL_SCREEN_W);
    lv_obj_set_x(
        sv_dashboard_lvgl_diagnostics_page_root(&renderer->diagnostics),
        SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX -
            SV_DASHBOARD_LVGL_SCREEN_W);
    renderer->page = SV_DASHBOARD_CORE_PAGE_COUNT;
    renderer->transition_page = SV_DASHBOARD_CORE_PAGE_COUNT;
    renderer->transition_source_page = SV_DASHBOARD_CORE_PAGE_COUNT;
    renderer->transition_target_page = SV_DASHBOARD_CORE_PAGE_COUNT;
    sv_dashboard_motion_track_set(
        &renderer->page_clip_motion,
        SV_DASHBOARD_LVGL_SCREEN_W);
    sv_dashboard_motion_track_set(
        &renderer->page_motion,
        SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX);
    sv_dashboard_motion_track_set(&renderer->page_choreography_motion, 0);
    renderer->page_clip_x = SV_DASHBOARD_LVGL_SCREEN_W;
    renderer->page_child_x = SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX;
    renderer->page_list_opa = LV_OPA_COVER;
    renderer->page_list_header_opa = LV_OPA_COVER;
    renderer->page_detail_header_opa = LV_OPA_TRANSP;
    renderer->staggered_motion.enabled = renderer->config.staggered_page_motion;
    renderer->initialized = true;
    *out_renderer = renderer;
    return true;
}

void sv_dashboard_lvgl_reset_presentation(sv_dashboard_lvgl_t *renderer)
{
    if(renderer == NULL || !renderer->initialized) return;
    renderer->staggered_motion = (sv_dashboard_page_motion_t) {
        .enabled = renderer->config.staggered_page_motion,
    };

    park_overlay_page(
        renderer->detail_cover,
        sv_dashboard_lvgl_detail_page_root(&renderer->detail));
    park_overlay_page(
        renderer->diagnostics_cover,
        sv_dashboard_lvgl_diagnostics_page_root(&renderer->diagnostics));
    lv_obj_clear_flag(
        sv_dashboard_lvgl_mission_board_page_root(&renderer->mission_board),
        LV_OBJ_FLAG_HIDDEN);
    renderer->transition_root = NULL;
    renderer->transition_content = NULL;
    renderer->transition_exiting = false;
    renderer->transition_page = SV_DASHBOARD_CORE_PAGE_COUNT;
    sv_dashboard_motion_track_set(
        &renderer->page_clip_motion,
        SV_DASHBOARD_LVGL_SCREEN_W);
    sv_dashboard_motion_track_set(
        &renderer->page_motion,
        SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX);
    sv_dashboard_motion_track_set(&renderer->page_choreography_motion, 0);
    renderer->page_clip_x = SV_DASHBOARD_LVGL_SCREEN_W;
    renderer->page_child_x = SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX;
    renderer->page_selected_row_x = 0;
    renderer->page_list_x = 0;
    renderer->page_choreography_elapsed_ms = 0U;
    renderer->page_progress_q16 = 65535U;
    renderer->page_choreography_progress_q16 = 0U;
    renderer->page_choreography = SV_DASHBOARD_PAGE_CHOREOGRAPHY_NONE;
    renderer->page_list_opa = LV_OPA_COVER;
    renderer->page_list_header_opa = LV_OPA_COVER;
    renderer->page_detail_header_opa = LV_OPA_TRANSP;
    renderer->page_bump_enabled = false;
    renderer->page = SV_DASHBOARD_CORE_PAGE_COUNT;
    sv_dashboard_lvgl_mission_board_page_reset(&renderer->mission_board);
    sv_dashboard_lvgl_detail_page_reset(&renderer->detail);
}

static lv_obj_t *page_object(sv_dashboard_lvgl_t *renderer,
                             sv_dashboard_core_page_t page)
{
    switch(page) {
    case SV_DASHBOARD_CORE_PAGE_DETAIL:
        return renderer->detail_cover;
    case SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS:
        return renderer->diagnostics_cover;
    case SV_DASHBOARD_CORE_PAGE_LIST:
    case SV_DASHBOARD_CORE_PAGE_COUNT:
    default:
        return sv_dashboard_lvgl_mission_board_page_root(
            &renderer->mission_board);
    }
}

static lv_obj_t *page_content_object(sv_dashboard_lvgl_t *renderer,
                                     sv_dashboard_core_page_t page)
{
    switch(page) {
    case SV_DASHBOARD_CORE_PAGE_DETAIL:
        return sv_dashboard_lvgl_detail_page_root(&renderer->detail);
    case SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS:
        return sv_dashboard_lvgl_diagnostics_page_root(
            &renderer->diagnostics);
    case SV_DASHBOARD_CORE_PAGE_LIST:
    case SV_DASHBOARD_CORE_PAGE_COUNT:
    default:
        return sv_dashboard_lvgl_mission_board_page_root(
            &renderer->mission_board);
    }
}

static void park_overlay_page(lv_obj_t *cover, lv_obj_t *content)
{
    if(cover == NULL || content == NULL) return;
    lv_obj_add_flag(cover, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_x(cover, SV_DASHBOARD_LVGL_SCREEN_W);
    lv_obj_set_width(cover, SV_DASHBOARD_LVGL_SCREEN_W);
    lv_obj_set_x(content,
                 SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX -
                     SV_DASHBOARD_LVGL_SCREEN_W);
}

static void hide_inactive_overlay_pages(sv_dashboard_lvgl_t *renderer,
                                        lv_obj_t *active_page)
{
    struct {
        lv_obj_t *cover;
        lv_obj_t *content;
    } pages[] = {
        {renderer->detail_cover,
         sv_dashboard_lvgl_detail_page_root(&renderer->detail)},
        {renderer->diagnostics_cover,
         sv_dashboard_lvgl_diagnostics_page_root(&renderer->diagnostics)},
    };
    for(size_t index = 0U; index < sizeof(pages) / sizeof(pages[0]); ++index) {
        if(pages[index].cover == active_page) continue;
        park_overlay_page(pages[index].cover, pages[index].content);
    }
}

static bool page_transition_active(const sv_dashboard_lvgl_t *renderer)
{
    return renderer != NULL &&
           ((renderer->staggered_motion.enabled && !renderer->staggered_motion.suspended &&
             renderer->staggered_motion.transition_active) ||
            renderer->page_choreography !=
                SV_DASHBOARD_PAGE_CHOREOGRAPHY_NONE ||
            renderer->page_clip_motion.active ||
            renderer->page_motion.active);
}

static bool is_list_detail_page(sv_dashboard_core_page_t page)
{
    return page == SV_DASHBOARD_CORE_PAGE_LIST ||
           page == SV_DASHBOARD_CORE_PAGE_DETAIL;
}

/* When returning to the list, the page fades in alongside the navigation; only the decorative animation effects are disabled, and the user's input boxes are not repositioned.
 * The first frame remains in the Detail state; subsequent frames are held in the exit state by the shared transition controller. */
static bool list_navigation_during_transition(
    const sv_dashboard_lvgl_t *renderer,
    sv_dashboard_core_page_t next_page)
{
    return renderer->config.staggered_page_motion &&
        next_page == SV_DASHBOARD_CORE_PAGE_LIST &&
        (renderer->page == SV_DASHBOARD_CORE_PAGE_DETAIL ||
         (renderer->page == SV_DASHBOARD_CORE_PAGE_LIST &&
          renderer->staggered_motion.transition_active &&
          !renderer->staggered_motion.detail));
}

static bool list_detail_transition_requested(
    const sv_dashboard_lvgl_t *renderer,
    sv_dashboard_core_page_t next_page)
{
    if(renderer == NULL || !is_list_detail_page(next_page)) return false;
    if(renderer->page_choreography !=
       SV_DASHBOARD_PAGE_CHOREOGRAPHY_NONE) return true;
    return is_list_detail_page(renderer->page) &&
           renderer->page != next_page;
}

static uint8_t transition_animated_node_reservation(
    const sv_dashboard_lvgl_t *renderer,
    sv_dashboard_core_page_t next_page)
{
    if(renderer->config.staggered_page_motion && is_list_detail_page(next_page) &&
       (renderer->page != next_page || renderer->staggered_motion.transition_active)) {
        /* Reserve two nodes for the list: the selection box and track; the total budget should still not exceed 48. */
        return SV_DASHBOARD_PAGE_MOTION_MAX_NODES -
            (list_navigation_during_transition(renderer, next_page) ? 2U : 0U);
    }
    return list_detail_transition_requested(renderer, next_page) ?
        SV_DASHBOARD_PAGE_CHOREOGRAPHY_ANIMATED_NODES :
        SV_DASHBOARD_PAGE_TRANSITION_ANIMATED_NODES;
}

static uint16_t delayed_phase_q16(uint32_t elapsed_ms,
                                  uint32_t delay_ms,
                                  uint32_t duration_ms,
                                  sv_dashboard_motion_easing_t easing)
{
    if(elapsed_ms <= delay_ms) return 0U;
    uint32_t local_ms = elapsed_ms - delay_ms;
    if(local_ms >= duration_ms || duration_ms == 0U) return UINT16_MAX;
    uint16_t phase = (uint16_t)(((uint64_t)local_ms * UINT16_MAX) /
                                duration_ms);
    return sv_dashboard_motion_ease_q16(easing, phase);
}

static lv_opa_t opacity_from_phase(lv_opa_t from,
                                   lv_opa_t to,
                                   uint16_t phase_q16)
{
    int32_t opacity = sv_dashboard_motion_lerp(from, to, phase_q16);
    if(opacity < LV_OPA_TRANSP) opacity = LV_OPA_TRANSP;
    if(opacity > LV_OPA_COVER) opacity = LV_OPA_COVER;
    return (lv_opa_t)opacity;
}

static int32_t selected_row_bump_x(uint32_t elapsed_ms)
{
    if(elapsed_ms >= SV_DASHBOARD_MOTION_PAGE_BUMP_MS) return 0;
    const uint32_t half_ms = SV_DASHBOARD_MOTION_PAGE_BUMP_MS / 2U;
    uint16_t phase;
    if(elapsed_ms <= half_ms) {
        phase = delayed_phase_q16(
            elapsed_ms, 0U, half_ms, SV_DASHBOARD_MOTION_EASE_OUT);
        return sv_dashboard_motion_lerp(0, 10, phase);
    }
    phase = delayed_phase_q16(
        elapsed_ms, half_ms,
        SV_DASHBOARD_MOTION_PAGE_BUMP_MS - half_ms,
        SV_DASHBOARD_MOTION_EASE_IN_OUT);
    return sv_dashboard_motion_lerp(10, 0, phase);
}

static void clip_list_behind_detail(sv_dashboard_lvgl_t *renderer,
                                    int32_t detail_edge_x)
{
    lv_obj_t *root = renderer->mission_board.root;
    if(root == NULL) return;
    /* Keep the sampling bounds of scaled A8 markers outside the visible edge.
     * The rest is covered by Detail's opaque background and need not be drawn.
     * Children use fixed geometry, so this changes clipping, not their layout. */
    const int32_t guard = 2 * SV_DASHBOARD_LVGL_MARKER_GLOW_SIZE;
    int32_t width = detail_edge_x <= 0 ? 0 :
        LV_MIN(detail_edge_x + guard, SV_DASHBOARD_LVGL_SCREEN_W);
    if(lv_obj_get_style_width(root, LV_PART_MAIN) != width) {
        lv_obj_set_width(root, width);
    }
}

static void apply_page_choreography(sv_dashboard_lvgl_t *renderer,
                                    uint32_t elapsed_ms)
{
    if(renderer == NULL) return;
    if(elapsed_ms > SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS) {
        elapsed_ms = SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS;
    }
    renderer->page_choreography_elapsed_ms = elapsed_ms;
    renderer->page_choreography_progress_q16 =
        (uint16_t)(((uint64_t)elapsed_ms * UINT16_MAX) /
                   SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS);

    uint16_t content_phase = delayed_phase_q16(
        elapsed_ms,
        SV_DASHBOARD_MOTION_PAGE_LEAD_MS,
        SV_DASHBOARD_MOTION_PAGE_CONTENT_MS,
        SV_DASHBOARD_MOTION_EASE_IN_OUT);
    uint16_t header_phase = delayed_phase_q16(
        elapsed_ms,
        SV_DASHBOARD_MOTION_PAGE_LEAD_MS,
        SV_DASHBOARD_MOTION_PAGE_HEADER_MS,
        SV_DASHBOARD_MOTION_EASE_IN_OUT);
    uint16_t reveal_phase = delayed_phase_q16(
        elapsed_ms,
        SV_DASHBOARD_MOTION_PAGE_LEAD_MS,
        SV_DASHBOARD_MOTION_PAGE_MS,
        SV_DASHBOARD_MOTION_EASE_OUT);

    renderer->page_selected_row_x = renderer->page_bump_enabled ?
        selected_row_bump_x(elapsed_ms) : 0;
    renderer->page_list_x = sv_dashboard_motion_lerp(
        0, -SV_DASHBOARD_MOTION_PAGE_LIST_TRANSLATION_PX, content_phase);
    renderer->page_list_opa = opacity_from_phase(
        LV_OPA_COVER, LV_OPA_TRANSP, content_phase);
    renderer->page_list_header_opa = opacity_from_phase(
        LV_OPA_COVER, LV_OPA_TRANSP, header_phase);
    renderer->page_detail_header_opa = opacity_from_phase(
        LV_OPA_TRANSP, LV_OPA_COVER, header_phase);

    sv_dashboard_lvgl_mission_board_page_present_transition(
        &renderer->mission_board,
        renderer->page_selected_row_x,
        renderer->page_list_x,
        renderer->page_list_opa,
        renderer->page_list_header_opa,
        renderer->page_list_opa);
    uint32_t detail_elapsed_ms = elapsed_ms >
        SV_DASHBOARD_MOTION_PAGE_LEAD_MS ?
        elapsed_ms - SV_DASHBOARD_MOTION_PAGE_LEAD_MS : 0U;
    sv_dashboard_lvgl_detail_page_present_transition(
        &renderer->detail,
        detail_elapsed_ms,
        renderer->page_choreography ==
            SV_DASHBOARD_PAGE_CHOREOGRAPHY_ENTER_DETAIL);

    int32_t clip_x = sv_dashboard_motion_lerp(
        SV_DASHBOARD_LVGL_SCREEN_W, 0, reveal_phase);
    int32_t child_x = sv_dashboard_motion_lerp(
        SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX, 0, reveal_phase);
    int32_t previous_clip_x = renderer->page_clip_x;
    clip_list_behind_detail(renderer, clip_x);
    renderer->page_clip_x = clip_x;
    renderer->page_child_x = child_x;
    renderer->page_progress_q16 = reveal_phase;
    if(renderer->transition_root != NULL &&
       renderer->transition_content != NULL) {
        lv_obj_set_x(renderer->transition_root, clip_x);
        lv_obj_set_x(renderer->transition_content, child_x - clip_x);
        invalidate_page_reveal(renderer, previous_clip_x, clip_x);
    }
}

static void settle_page_choreography(sv_dashboard_lvgl_t *renderer,
                                     bool detail_visible)
{
    if(renderer == NULL) return;
    uint32_t elapsed_ms = detail_visible ?
        SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS : 0U;
    sv_dashboard_motion_track_set(
        &renderer->page_choreography_motion, (int32_t)elapsed_ms);
    apply_page_choreography(renderer, elapsed_ms);
    sv_dashboard_lvgl_mission_board_page_settle_transition(
        &renderer->mission_board, !detail_visible);
    sv_dashboard_lvgl_detail_page_settle_transition(
        &renderer->detail, detail_visible);
    /* Restore retained geometry for cancellation and subsequent transitions. */
    clip_list_behind_detail(renderer, SV_DASHBOARD_LVGL_SCREEN_W);
    renderer->page_bump_enabled = false;
    renderer->page_choreography = SV_DASHBOARD_PAGE_CHOREOGRAPHY_NONE;
}

static void finish_page_choreography(sv_dashboard_lvgl_t *renderer,
                                     bool detail_visible)
{
    settle_page_choreography(renderer, detail_visible);
    if(detail_visible) {
        if(renderer->detail_cover != NULL) {
            lv_obj_clear_flag(renderer->detail_cover, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_x(renderer->detail_cover, 0);
        }
        lv_obj_set_x(sv_dashboard_lvgl_detail_page_root(&renderer->detail), 0);
    } else {
        park_overlay_page(
            renderer->detail_cover,
            sv_dashboard_lvgl_detail_page_root(&renderer->detail));
        sv_dashboard_lvgl_detail_page_deactivate(&renderer->detail);
    }
    renderer->transition_root = NULL;
    renderer->transition_content = NULL;
    renderer->transition_exiting = false;
}

static void step_list_detail_choreography(sv_dashboard_lvgl_t *renderer,
                                          uint32_t now_ms)
{
    if(renderer == NULL || renderer->page_choreography ==
       SV_DASHBOARD_PAGE_CHOREOGRAPHY_NONE) return;
    int32_t sample = sv_dashboard_motion_track_sample(
        &renderer->page_choreography_motion, now_ms);
    if(sample < 0) sample = 0;
    if(sample > SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS) {
        sample = SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS;
    }
    apply_page_choreography(renderer, (uint32_t)sample);
    if(!renderer->page_choreography_motion.active) {
        finish_page_choreography(
            renderer,
            renderer->page_choreography_motion.to != 0);
    }
}

static void invalidate_page_reveal(sv_dashboard_lvgl_t *renderer,
                                   int32_t previous_clip_x,
                                   int32_t clip_x)
{
    if(renderer == NULL || renderer->root == NULL ||
       previous_clip_x == clip_x) {
        return;
    }
    int32_t left = previous_clip_x < clip_x ? previous_clip_x : clip_x;
    int32_t right = previous_clip_x < clip_x ? clip_x : previous_clip_x;
    if(left < 0) left = 0;
    if(right > SV_DASHBOARD_LVGL_SCREEN_W) {
        right = SV_DASHBOARD_LVGL_SCREEN_W;
    }
    if(left >= right) return;

    lv_area_t root_area;
    lv_obj_get_coords(renderer->root, &root_area);
    lv_area_t reveal = {
        .x1 = root_area.x1 + left,
        .y1 = root_area.y1,
        .x2 = root_area.x1 + right - 1,
        .y2 = root_area.y1 + SV_DASHBOARD_LVGL_SCREEN_H - 1,
    };
    lv_obj_invalidate_area(renderer->root, &reveal);
}

static void step_page_transition(sv_dashboard_lvgl_t *renderer,
                                 uint32_t now_ms)
{
    if(renderer->page_choreography !=
       SV_DASHBOARD_PAGE_CHOREOGRAPHY_NONE) {
        step_list_detail_choreography(renderer, now_ms);
        return;
    }
    renderer->page_progress_q16 = sv_dashboard_motion_track_progress_q16(
        &renderer->page_clip_motion, now_ms);
    if(renderer->transition_root == NULL ||
       renderer->transition_content == NULL) return;
    int32_t clip_x = sv_dashboard_motion_track_sample(
        &renderer->page_clip_motion, now_ms);
    int32_t child_x = sv_dashboard_motion_track_sample(
        &renderer->page_motion, now_ms);
    if(clip_x < 0) clip_x = 0;
    if(clip_x > SV_DASHBOARD_LVGL_SCREEN_W) {
        clip_x = SV_DASHBOARD_LVGL_SCREEN_W;
    }
    int32_t previous_clip_x = renderer->page_clip_x;
    renderer->page_clip_x = clip_x;
    renderer->page_child_x = child_x;
    lv_obj_set_x(renderer->transition_root, clip_x);
    lv_obj_set_x(renderer->transition_content, child_x - clip_x);
    /* A transparent moving clip does not reliably invalidate the pixels it
     * uncovers with a partial framebuffer. Redraw only the newly crossed
     * vertical strip so the retained Mission Board is visible throughout a
     * Detail back transition without forcing a full-screen refresh. */
    invalidate_page_reveal(renderer, previous_clip_x, clip_x);
    if(!page_transition_active(renderer)) {
        if(renderer->transition_exiting) {
            park_overlay_page(renderer->transition_root,
                              renderer->transition_content);
        }
        renderer->transition_root = NULL;
        renderer->transition_content = NULL;
        renderer->transition_exiting = false;
    }
}

static void start_list_detail_choreography(
    sv_dashboard_lvgl_t *renderer,
    bool enter_detail,
    uint32_t now_ms)
{
    int32_t current = renderer->page_choreography !=
        SV_DASHBOARD_PAGE_CHOREOGRAPHY_NONE ?
        sv_dashboard_motion_track_sample(
            &renderer->page_choreography_motion, now_ms) :
        (renderer->page == SV_DASHBOARD_CORE_PAGE_DETAIL ?
            SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS : 0);
    if(current < 0) current = 0;
    if(current > SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS) {
        current = SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS;
    }
    int32_t target = enter_detail ?
        SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS : 0;
    renderer->page_bump_enabled = enter_detail ||
        (renderer->page_bump_enabled &&
         current < SV_DASHBOARD_MOTION_PAGE_BUMP_MS);
    renderer->page_choreography = enter_detail ?
        SV_DASHBOARD_PAGE_CHOREOGRAPHY_ENTER_DETAIL :
        SV_DASHBOARD_PAGE_CHOREOGRAPHY_EXIT_DETAIL;
    renderer->transition_root = renderer->detail_cover;
    renderer->transition_content =
        sv_dashboard_lvgl_detail_page_root(&renderer->detail);
    renderer->transition_exiting = !enter_detail;
    lv_obj_clear_flag(renderer->detail_cover, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(renderer->transition_content, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(
        sv_dashboard_lvgl_mission_board_page_root(&renderer->mission_board),
        LV_OBJ_FLAG_HIDDEN);
    sv_dashboard_motion_track_set(&renderer->page_clip_motion,
        enter_detail ? 0 : SV_DASHBOARD_LVGL_SCREEN_W);
    sv_dashboard_motion_track_set(&renderer->page_motion,
        enter_detail ? 0 : SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX);
    uint32_t duration_ms = (uint32_t)(target > current ?
        target - current : current - target);
    sv_dashboard_motion_track_retarget(
        &renderer->page_choreography_motion,
        current,
        target,
        now_ms,
        duration_ms,
        SV_DASHBOARD_MOTION_EASE_LINEAR,
        renderer->config.reduced_motion);
    apply_page_choreography(renderer, (uint32_t)current);
    if(!renderer->page_choreography_motion.active) {
        finish_page_choreography(renderer, enter_detail);
    }
}

static void transition_page(sv_dashboard_lvgl_t *renderer,
                            sv_dashboard_core_page_t next_page,
                            uint32_t now_ms)
{
    step_page_transition(renderer, now_ms);
    if(next_page == renderer->page) return;

    if(!is_list_detail_page(next_page) && renderer->page_choreography !=
       SV_DASHBOARD_PAGE_CHOREOGRAPHY_NONE) {
        finish_page_choreography(
            renderer, renderer->page == SV_DASHBOARD_CORE_PAGE_DETAIL);
    }

    if(renderer->page == SV_DASHBOARD_CORE_PAGE_COUNT &&
       next_page == SV_DASHBOARD_CORE_PAGE_LIST) {
        renderer->transition_source_page = renderer->page;
        renderer->transition_target_page = next_page;
        renderer->transition_page = next_page;
        renderer->page = next_page;
        return;
    }

    renderer->transition_generation++;
    renderer->transition_source_page = renderer->page;
    renderer->transition_target_page = next_page;

    lv_obj_t *next = page_object(renderer, next_page);
    lv_obj_t *next_content = page_content_object(renderer, next_page);
    lv_obj_t *list_page = sv_dashboard_lvgl_mission_board_page_root(
        &renderer->mission_board);
    lv_obj_clear_flag(list_page, LV_OBJ_FLAG_HIDDEN);

    if(renderer->config.staggered_page_motion &&
       list_detail_transition_requested(renderer, next_page)) {
        /* The last frame of exit is displayed by the shared controller; at this point, it is not possible to clear the still visible details. */
        finish_page_choreography(renderer, true);
        renderer->page = next_page;
        renderer->transition_page = next_page;
        return;
    }

    if(list_detail_transition_requested(renderer, next_page)) {
        hide_inactive_overlay_pages(renderer, renderer->detail_cover);
        start_list_detail_choreography(
            renderer,
            next_page == SV_DASHBOARD_CORE_PAGE_DETAIL,
            now_ms);
        renderer->page = next_page;
        renderer->transition_page = next_page;
        return;
    }

    if(next_page == SV_DASHBOARD_CORE_PAGE_LIST) {
        lv_obj_t *current = renderer->transition_root != NULL ?
            renderer->transition_root : page_object(renderer, renderer->page);
        lv_obj_t *current_content = renderer->transition_content != NULL ?
            renderer->transition_content :
            page_content_object(renderer, renderer->page);
        hide_inactive_overlay_pages(renderer, current);
        if(current != list_page) {
            int32_t visible_clip_x = renderer->page_clip_x;
            int32_t visible_child_x = renderer->page_child_x;
            lv_obj_clear_flag(current, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(current_content, LV_OBJ_FLAG_HIDDEN);
            sv_dashboard_motion_track_retarget(
                &renderer->page_clip_motion, visible_clip_x,
                SV_DASHBOARD_LVGL_SCREEN_W,
                now_ms, SV_DASHBOARD_MOTION_PAGE_MS,
                SV_DASHBOARD_MOTION_EASE_IN_OUT,
                renderer->config.reduced_motion);
            sv_dashboard_motion_track_retarget(
                &renderer->page_motion, visible_child_x,
                SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX,
                now_ms, SV_DASHBOARD_MOTION_PAGE_MS,
                SV_DASHBOARD_MOTION_EASE_IN_OUT,
                renderer->config.reduced_motion);
            renderer->transition_root = current;
            renderer->transition_content = current_content;
            renderer->transition_exiting = true;
        }
    } else {
        if(renderer->transition_root != NULL &&
           renderer->transition_root != next) {
            park_overlay_page(renderer->transition_root,
                              renderer->transition_content);
        }
        hide_inactive_overlay_pages(renderer, next);
        bool parked = lv_obj_has_flag(next, LV_OBJ_FLAG_HIDDEN);
        int32_t visible_clip_x = parked ?
            SV_DASHBOARD_LVGL_SCREEN_W : renderer->page_clip_x;
        int32_t visible_child_x = parked ?
            SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX :
            renderer->page_child_x;
        lv_obj_clear_flag(next, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(next_content, LV_OBJ_FLAG_HIDDEN);
        sv_dashboard_motion_track_retarget(
            &renderer->page_clip_motion, visible_clip_x, 0,
            now_ms, SV_DASHBOARD_MOTION_PAGE_MS,
            SV_DASHBOARD_MOTION_EASE_OUT,
            renderer->config.reduced_motion);
        sv_dashboard_motion_track_retarget(
            &renderer->page_motion, visible_child_x, 0,
            now_ms, SV_DASHBOARD_MOTION_PAGE_MS,
            SV_DASHBOARD_MOTION_EASE_OUT,
            renderer->config.reduced_motion);
        renderer->transition_root = next;
        renderer->transition_content = next_content;
        renderer->transition_exiting = false;
    }
    renderer->page = next_page;
    renderer->transition_page = next_page;
    step_page_transition(renderer, now_ms);
}

void sv_dashboard_lvgl_render(sv_dashboard_lvgl_t *renderer,
                              const sv_dashboard_render_state_t *state,
                              uint32_t now_ms)
{
    if(renderer == NULL || !renderer->initialized || state == NULL) return;
    renderer->now_ms = now_ms;
    sv_dashboard_core_page_t page = sv_dashboard_core_page_normalize(state->page);
    if(page == SV_DASHBOARD_CORE_PAGE_DETAIL &&
       renderer->page != SV_DASHBOARD_CORE_PAGE_DETAIL) {
        sv_dashboard_lvgl_detail_page_prepare_enter(&renderer->detail, state);
    }
    bool leaving_detail_for_list =
        renderer->page == SV_DASHBOARD_CORE_PAGE_DETAIL &&
        page == SV_DASHBOARD_CORE_PAGE_LIST;
    /* For shared page animations, transition_root should not be used. The details that have not yet been dismissed must also be preserved during host refresh. */
    bool detail_transition_visible = page_transition_active(renderer) &&
        (renderer->transition_root == renderer->detail_cover ||
         (renderer->staggered_motion.enabled &&
          !renderer->staggered_motion.suspended &&
          renderer->staggered_motion.transition_active));
    if(page != SV_DASHBOARD_CORE_PAGE_DETAIL && !leaving_detail_for_list &&
       !detail_transition_visible) {
        sv_dashboard_lvgl_detail_page_deactivate(&renderer->detail);
    }
    uint8_t periodic_budget = SV_DASHBOARD_MOTION_MAX_PERIODIC_CONTROLLERS;
    bool initial_list = renderer->page == SV_DASHBOARD_CORE_PAGE_COUNT &&
                        page == SV_DASHBOARD_CORE_PAGE_LIST;
    bool page_transition_reserved = !initial_list &&
        (page != renderer->page || page_transition_active(renderer));
    bool list_navigation_visible = page_transition_reserved &&
        list_navigation_during_transition(renderer, page);
    uint8_t logical_reserved = page_transition_reserved ?
        SV_DASHBOARD_PAGE_TRANSITION_LOGICAL_CONTROLLERS : 0U;
    uint8_t page_logical_budget = (uint8_t)(
        SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS - logical_reserved);
    uint8_t animated_reserved = page_transition_reserved ?
        transition_animated_node_reservation(renderer, page) : 0U;
    uint8_t animated_budget = (uint8_t)(
        (renderer->config.staggered_page_motion ? SV_DASHBOARD_PAGE_MOTION_MAX_NODES :
         SV_DASHBOARD_MOTION_MAX_ANIMATED_NODES) - animated_reserved);
    /* Mission is a retained page. While Detail is visible it is parked and
     * hidden; re-projecting every provider, token card, row text, and row
     * position on each host revision only dirties an off-screen tree and
     * competes with the visible Detail render on the LVGL worker. Re-render
     * it when it is the visible page (including the first frame of a return
     * transition). Returning List keeps its navigation tracks alive. */
    if(page == SV_DASHBOARD_CORE_PAGE_LIST) {
        sv_dashboard_lvgl_mission_board_page_render(
            &renderer->mission_board,
            state,
            now_ms,
            !page_transition_reserved || list_navigation_visible,
            list_navigation_visible ? 0U : periodic_budget,
            page_logical_budget,
            animated_budget);
    }
    if(page_transition_reserved && !list_navigation_visible) {
        sv_dashboard_lvgl_mission_board_page_settle_motion(
            &renderer->mission_board, now_ms);
    }
    if(page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        sv_dashboard_lvgl_detail_page_render(
            &renderer->detail, state, now_ms, !page_transition_reserved,
            periodic_budget, page_logical_budget, animated_budget);
    }
    transition_page(renderer, page, now_ms);
    sv_dashboard_page_motion_present(&renderer->staggered_motion, renderer, state, now_ms);
    if(state->workspace.connection == SV_APP_CONNECTION_DISCONNECTED) {
        cancel_renderer_animations(renderer);
    }
    uint8_t page_logical = 0U;
    uint8_t page_periodic = 0U;
    uint8_t page_animated = 0U;
    if(page == SV_DASHBOARD_CORE_PAGE_LIST) {
        page_logical = renderer->mission_board.logical_controller_count;
        page_periodic = renderer->mission_board.periodic_controller_count;
        page_animated = renderer->mission_board.animated_node_count;
    } else if(page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        page_logical = renderer->detail.logical_controller_count;
        page_periodic = renderer->detail.periodic_controller_count;
        page_animated = renderer->detail.animated_node_count;
    }
    renderer->periodic_controller_count = page_periodic;
    renderer->logical_controller_count = (uint8_t)(
        page_logical +
        (page_transition_active(renderer) ?
            SV_DASHBOARD_PAGE_TRANSITION_LOGICAL_CONTROLLERS : 0U));
    renderer->animated_node_count = (uint8_t)(
        page_animated +
        (page_transition_active(renderer) ?
            transition_animated_node_reservation(renderer, page) : 0U));
    if(renderer->config.staggered_page_motion) {
        uint8_t shared = sv_dashboard_page_motion_controllers(&renderer->staggered_motion);
        renderer->logical_controller_count = page_logical + shared;
        if(shared) renderer->animated_node_count = page_animated + renderer->staggered_motion.animated_nodes;
    }
    renderer->revision = state->revision;
}

void sv_dashboard_lvgl_render_diagnostics(
    sv_dashboard_lvgl_t *renderer,
    const sv_diagnostics_projection_t *presentation,
    uint32_t now_ms)
{
    if(renderer == NULL || !renderer->initialized || presentation == NULL) {
        return;
    }

    sv_dashboard_lvgl_diagnostics_page_render(
        &renderer->diagnostics, presentation);
    renderer->now_ms = now_ms;
    sv_dashboard_lvgl_mission_board_page_settle_motion(
        &renderer->mission_board, now_ms);
    transition_page(renderer, SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS, now_ms);
    sv_dashboard_page_motion_stop(&renderer->staggered_motion, renderer, now_ms);
    renderer->periodic_controller_count = 0U;
    renderer->logical_controller_count =
        page_transition_active(renderer) ?
            SV_DASHBOARD_PAGE_TRANSITION_LOGICAL_CONTROLLERS : 0U;
    renderer->animated_node_count =
        page_transition_active(renderer) ?
            SV_DASHBOARD_PAGE_TRANSITION_ANIMATED_NODES : 0U;
}

void sv_dashboard_lvgl_tick(sv_dashboard_lvgl_t *renderer,
                            uint32_t now_ms)
{
    if(renderer == NULL || !renderer->initialized) return;

    renderer->now_ms = now_ms;
    uint8_t periodic_budget = SV_DASHBOARD_MOTION_MAX_PERIODIC_CONTROLLERS;
    bool page_transition_reserved = page_transition_active(renderer);
    bool list_navigation_visible = page_transition_reserved &&
        list_navigation_during_transition(renderer, renderer->page);
    uint8_t logical_reserved = page_transition_reserved ?
        SV_DASHBOARD_PAGE_TRANSITION_LOGICAL_CONTROLLERS : 0U;
    uint8_t page_logical_budget = (uint8_t)(
        SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS - logical_reserved);
    uint8_t animated_reserved = page_transition_reserved ?
        transition_animated_node_reservation(renderer, renderer->page) : 0U;
    uint8_t animated_budget = (uint8_t)(
        (renderer->config.staggered_page_motion ? SV_DASHBOARD_PAGE_MOTION_MAX_NODES :
         SV_DASHBOARD_MOTION_MAX_ANIMATED_NODES) - animated_reserved);

    if(renderer->page == SV_DASHBOARD_CORE_PAGE_LIST) {
        sv_dashboard_lvgl_mission_board_page_tick_motion(
            &renderer->mission_board, now_ms,
            !page_transition_reserved || list_navigation_visible,
            list_navigation_visible ? 0U : periodic_budget,
            page_logical_budget, animated_budget);
    } else if(renderer->page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        sv_dashboard_lvgl_detail_page_tick_motion(
            &renderer->detail, now_ms, !page_transition_reserved,
            periodic_budget, page_logical_budget, animated_budget);
    }
    if(page_transition_reserved && !list_navigation_visible) {
        sv_dashboard_lvgl_mission_board_page_settle_motion(
            &renderer->mission_board, now_ms);
    }
    step_page_transition(renderer, now_ms);
    sv_dashboard_page_motion_present(&renderer->staggered_motion, renderer, NULL, now_ms);

    uint8_t page_logical = 0U;
    uint8_t page_periodic = 0U;
    uint8_t page_animated = 0U;
    if(renderer->page == SV_DASHBOARD_CORE_PAGE_LIST) {
        page_logical = renderer->mission_board.logical_controller_count;
        page_periodic = renderer->mission_board.periodic_controller_count;
        page_animated = renderer->mission_board.animated_node_count;
    } else if(renderer->page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        page_logical = renderer->detail.logical_controller_count;
        page_periodic = renderer->detail.periodic_controller_count;
        page_animated = renderer->detail.animated_node_count;
    }
    renderer->periodic_controller_count = page_periodic;
    renderer->logical_controller_count = (uint8_t)(
        page_logical +
        (page_transition_active(renderer) ?
            SV_DASHBOARD_PAGE_TRANSITION_LOGICAL_CONTROLLERS : 0U));
    renderer->animated_node_count = (uint8_t)(
        page_animated +
        (page_transition_active(renderer) ?
            transition_animated_node_reservation(
                renderer, renderer->page) : 0U));
    if(renderer->config.staggered_page_motion) {
        uint8_t shared = sv_dashboard_page_motion_controllers(&renderer->staggered_motion);
        renderer->logical_controller_count = page_logical + shared;
        if(shared) renderer->animated_node_count = page_animated + renderer->staggered_motion.animated_nodes;
    }
}

lv_obj_t *sv_dashboard_lvgl_input_target(sv_dashboard_lvgl_t *renderer)
{
    return renderer != NULL && renderer->initialized ? renderer->root : NULL;
}

bool sv_dashboard_lvgl_detail_input_blocked(
    const sv_dashboard_lvgl_t *renderer)
{
    if(renderer == NULL || !renderer->initialized) return false;
    /* The List/Detail transition is only responsible for presentation; the semantic page has already been switched, and the navigation can continue to be entered.
     * The content identity switching and host handoff still protect the details, and it is not allowed to accidentally switch to the old screen. */
    if(renderer->page == SV_DASHBOARD_CORE_PAGE_LIST) return false;
    if(renderer->page != SV_DASHBOARD_CORE_PAGE_DETAIL)
        return page_transition_active(renderer);
    return renderer->detail.waiting_content_phase !=
               SV_DASHBOARD_WAITING_CONTENT_STABLE ||
           renderer->detail.content_phase !=
               SV_DASHBOARD_DETAIL_CONTENT_STABLE ||
           renderer->detail.handoff_pending || renderer->detail.handoff_active;
}

int32_t sv_dashboard_lvgl_list_scroll_y(
    const sv_dashboard_lvgl_t *renderer)
{
    if(renderer == NULL || !renderer->initialized) {
        return 0;
    }
    return sv_dashboard_lvgl_mission_board_page_scroll_y(
        &renderer->mission_board);
}

bool sv_dashboard_lvgl_detail_bounds(
    const sv_dashboard_lvgl_t *renderer,
    sv_detail_interaction_bounds_t *bounds)
{
    if(renderer == NULL || !renderer->initialized ||
       !sv_dashboard_lvgl_detail_page_bounds(&renderer->detail, bounds)) return false;
    if(renderer->config.staggered_page_motion &&
       (renderer->detail.state == SV_HOST_TASK_INPUT || renderer->detail.state == SV_HOST_TASK_APPROVE)) {
        sv_dashboard_page_motion_bounds(renderer, bounds);
    }
    return true;
}

bool sv_dashboard_lvgl_take_detail_history_rebase(
    sv_dashboard_lvgl_t *renderer,
    int32_t *out_delta_y)
{
    return renderer != NULL && renderer->initialized &&
           sv_dashboard_lvgl_detail_page_take_history_rebase(
               &renderer->detail, out_delta_y);
}

void sv_dashboard_lvgl_play_host_handoff(sv_dashboard_lvgl_t *renderer)
{
    if(renderer == NULL || !renderer->initialized ||
       renderer->page != SV_DASHBOARD_CORE_PAGE_DETAIL) return;
    sv_dashboard_lvgl_detail_page_play_host_handoff(&renderer->detail);
}

static sv_dashboard_lvgl_rect_t inspect_detail_rect(
    const sv_dashboard_lvgl_detail_rect_t *rect)
{
    if(rect == NULL) return (sv_dashboard_lvgl_rect_t) {0};
    return (sv_dashboard_lvgl_rect_t) {
        .x = rect->x,
        .y = rect->y,
        .width = rect->width,
        .height = rect->height,
    };
}

static sv_dashboard_lvgl_inspection_detail_t inspect_detail_surface(
    sv_dashboard_lvgl_detail_surface_t surface)
{
    switch(surface) {
    case SV_DASHBOARD_LVGL_DETAIL_SURFACE_HISTORY:
        return SV_DASHBOARD_LVGL_INSPECTION_DETAIL_HISTORY;
    case SV_DASHBOARD_LVGL_DETAIL_SURFACE_CONTEXT:
        return SV_DASHBOARD_LVGL_INSPECTION_DETAIL_CONTEXT;
    case SV_DASHBOARD_LVGL_DETAIL_SURFACE_VOICE:
        return SV_DASHBOARD_LVGL_INSPECTION_DETAIL_VOICE;
    case SV_DASHBOARD_LVGL_DETAIL_SURFACE_MAIN:
    default:
        return SV_DASHBOARD_LVGL_INSPECTION_DETAIL_MAIN;
    }
}

static uint64_t motion_digest_from_inspection(
    const sv_dashboard_lvgl_t *renderer,
    const sv_dashboard_lvgl_mission_board_inspection_t *mission,
    const sv_dashboard_lvgl_detail_page_inspection_t *detail);

bool sv_dashboard_lvgl_inspect(
    const sv_dashboard_lvgl_t *renderer,
    sv_dashboard_lvgl_inspection_t *out_inspection)
{
    if(renderer == NULL || !renderer->initialized ||
       out_inspection == NULL) {
        return false;
    }

    memset(out_inspection, 0, sizeof(*out_inspection));
    sv_dashboard_lvgl_mission_board_inspection_t mission = {0};
    sv_dashboard_lvgl_detail_page_inspection_t detail = {0};
    if(!sv_dashboard_lvgl_mission_board_page_inspect(
           &renderer->mission_board, &mission) ||
       !sv_dashboard_lvgl_detail_page_inspect(
           &renderer->detail, &detail)) return false;
    out_inspection->page = renderer->page;
    out_inspection->detail_surface = inspect_detail_surface(detail.surface);
    out_inspection->revision = renderer->revision;
    out_inspection->focus_index = mission.focus_index;
    out_inspection->window_start = mission.window_start;
    out_inspection->task_count = mission.task_count;
    out_inspection->token_expanded = mission.token_expanded;
    out_inspection->selection_transfer_active =
        mission.selection_transfer_active;
    out_inspection->token_transition_active =
        mission.token_transition_active;
    out_inspection->token_transition_target_expanded =
        mission.token_transition_target_expanded;
    out_inspection->token_transition_generation =
        mission.token_transition_generation;
    out_inspection->token_transition_phase_q16 =
        mission.token_transition_phase_q16;
    out_inspection->numeric_roll_active = mission.numeric_roll_active;
    out_inspection->numeric_roll_token_id = mission.numeric_roll_token_id;
    out_inspection->numeric_roll_generation =
        mission.numeric_roll_generation;
    out_inspection->numeric_roll_phase_q16 =
        mission.numeric_roll_phase_q16;
    out_inspection->numeric_roll_value_role =
        mission.numeric_roll_value_role;
    out_inspection->numeric_roll_changed_slot_count =
        mission.numeric_roll_changed_slot_count;
    out_inspection->numeric_roll_glyph_node_count =
        mission.numeric_roll_glyph_node_count;
    out_inspection->provider_health_color_active =
        mission.provider_health_color_active;
    out_inspection->provider_health_color_token_id =
        mission.provider_health_color_token_id;
    out_inspection->provider_health_color_generation =
        mission.provider_health_color_generation;
    out_inspection->provider_health_color_phase_q16 =
        mission.provider_health_color_phase_q16;
    out_inspection->provider_health_color_from_rgb =
        mission.provider_health_color_from_rgb;
    out_inspection->provider_health_color_to_rgb =
        mission.provider_health_color_to_rgb;
    out_inspection->provider_health_color_rgb =
        mission.provider_health_color_rgb;
    out_inspection->selection_color_rgb = mission.selection_color_rgb;
    out_inspection->detail_waiting_selection_active =
        detail.waiting_selection_active;
    out_inspection->detail_waiting_content_active =
        detail.waiting_content_active;
    out_inspection->detail_content_transition_active =
        detail.content_transition_active;
    out_inspection->list_scroll_y =
        sv_dashboard_lvgl_list_scroll_y(renderer);
    out_inspection->detail_track_y = detail.track_y;
    out_inspection->detail_scrollbar_thumb_y =
        detail.scrollbar_thumb_y;
    out_inspection->detail_scrollbar_thumb_height =
        detail.scrollbar_thumb_height;
    out_inspection->detail_waiting_selection_y =
        detail.waiting_selection_y;
    out_inspection->detail_waiting_selection_target_y =
        detail.waiting_selection_target_y;
    out_inspection->detail_waiting_content_y = detail.waiting_content_y;
    out_inspection->detail_waiting_content_direction =
        detail.waiting_content_direction;
    out_inspection->detail_waiting_content_opa = detail.waiting_content_opa;
    out_inspection->detail_history_active_index =
        detail.history_active_index;
    out_inspection->page_clip_x = renderer->page_clip_x;
    out_inspection->page_child_x = renderer->page_child_x;
    out_inspection->page_selected_row_x = renderer->page_selected_row_x;
    out_inspection->page_list_x = renderer->page_list_x;
    out_inspection->page_choreography_elapsed_ms =
        renderer->page_choreography_elapsed_ms;
    out_inspection->page_progress_q16 = renderer->page_progress_q16;
    out_inspection->page_choreography_progress_q16 =
        renderer->page_choreography_progress_q16;
    out_inspection->page_choreography =
        (uint8_t)renderer->page_choreography;
    out_inspection->page_list_opa = renderer->page_list_opa;
    out_inspection->page_list_header_opa = renderer->page_list_header_opa;
    out_inspection->page_detail_header_opa =
        renderer->page_detail_header_opa;
    out_inspection->transition_generation = renderer->transition_generation;
    out_inspection->transition_source_page = renderer->transition_source_page;
    out_inspection->transition_target_page = renderer->transition_target_page;
    out_inspection->focus_progress_q16 = mission.focus_progress_q16;
    out_inspection->scroll_progress_q16 = mission.scroll_progress_q16;
    out_inspection->detail_scroll_progress_q16 =
        detail.scroll_progress_q16;
    out_inspection->detail_waiting_selection_progress_q16 =
        detail.waiting_selection_progress_q16;
    out_inspection->detail_waiting_selected_option_id =
        detail.waiting_selected_option_id;
    out_inspection->detail_waiting_content_bound_id =
        detail.waiting_content_bound_id;
    out_inspection->detail_waiting_content_target_id =
        detail.waiting_content_target_id;
    out_inspection->detail_waiting_content_generation =
        detail.waiting_content_generation;
    out_inspection->detail_waiting_content_phase =
        (uint8_t)detail.waiting_content_phase;
    out_inspection->detail_content_transition_phase =
        (uint8_t)detail.content_transition_phase;
    out_inspection->detail_waiting_selected_option_index =
        detail.waiting_selected_option_index;
    out_inspection->detail_activity_dot_count = detail.activity_dot_count;
    out_inspection->logical_controller_count =
        renderer->logical_controller_count;
    out_inspection->periodic_controller_count =
        renderer->periodic_controller_count;
    out_inspection->animated_node_count = renderer->animated_node_count;
    out_inspection->motion_digest = motion_digest_from_inspection(
        renderer, &mission, &detail);
    out_inspection->detail_header_title =
        inspect_detail_rect(&detail.header_title);
    out_inspection->detail_status = inspect_detail_rect(&detail.status);
    out_inspection->detail_scroll_section_header =
        inspect_detail_rect(&detail.scroll_section_header);
    out_inspection->detail_scroll_section_meta =
        inspect_detail_rect(&detail.scroll_section_meta);
    out_inspection->detail_scrollbar = inspect_detail_rect(&detail.scrollbar);
    out_inspection->detail_header_marker =
        inspect_detail_rect(&detail.header_marker);
    out_inspection->detail_viewport = inspect_detail_rect(&detail.viewport);
    out_inspection->detail_history_timeline =
        inspect_detail_rect(&detail.history_timeline);
    out_inspection->detail_history_marker =
        inspect_detail_rect(&detail.history_marker);
    out_inspection->detail_history_line =
        inspect_detail_rect(&detail.history_line);
    out_inspection->detail_history_label =
        inspect_detail_rect(&detail.history_label);
    out_inspection->selection_frame = (sv_dashboard_lvgl_rect_t) {
        .x = mission.selection_x,
        .y = mission.selection_y,
        .width = mission.selection_width,
        .height = mission.selection_height,
    };
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        out_inspection->row_marker[index] = (sv_dashboard_lvgl_rect_t) {
            .x = mission.row_marker_x[index],
            .y = mission.row_marker_y[index],
            .width = mission.row_marker_width[index],
            .height = mission.row_marker_height[index],
        };
        out_inspection->row_task_id[index] = mission.row_task_id[index];
        out_inspection->row_focus_mix_q16[index] =
            mission.row_focus_mix_q16[index];
    }
    return true;
}

static uint64_t digest_mix(uint64_t hash, uint64_t value)
{
    hash ^= value;
    return hash * UINT64_C(1099511628211);
}

static uint64_t motion_digest_from_inspection(
    const sv_dashboard_lvgl_t *renderer,
    const sv_dashboard_lvgl_mission_board_inspection_t *mission,
    const sv_dashboard_lvgl_detail_page_inspection_t *detail)
{
    uint64_t hash = UINT64_C(1469598103934665603);
    hash = digest_mix(hash, renderer->page);
    hash = digest_mix(hash, renderer->page_progress_q16);
    hash = digest_mix(hash, renderer->page_choreography_progress_q16);
    hash = digest_mix(hash, renderer->page_choreography);
    hash = digest_mix(hash, (uint32_t)renderer->page_selected_row_x);
    hash = digest_mix(hash, (uint32_t)renderer->page_list_x);
    hash = digest_mix(hash, renderer->page_list_opa);
    hash = digest_mix(hash, renderer->page_list_header_opa);
    hash = digest_mix(hash, renderer->page_detail_header_opa);
    hash = digest_mix(hash, renderer->transition_generation);
    hash = digest_mix(hash, renderer->transition_source_page);
    hash = digest_mix(hash, renderer->transition_target_page);
    hash = digest_mix(hash, (uint32_t)renderer->page_clip_x);
    hash = digest_mix(hash, (uint32_t)renderer->page_child_x);
    hash = digest_mix(hash, mission->focus_progress_q16);
    hash = digest_mix(hash, mission->selection_transfer_active);
    hash = digest_mix(hash, mission->token_transition_active);
    hash = digest_mix(hash, mission->token_transition_target_expanded);
    hash = digest_mix(hash, mission->token_transition_generation);
    hash = digest_mix(hash, mission->token_transition_phase_q16);
    hash = digest_mix(hash, mission->numeric_roll_active);
    hash = digest_mix(hash, mission->numeric_roll_token_id);
    hash = digest_mix(hash, mission->numeric_roll_generation);
    hash = digest_mix(hash, mission->numeric_roll_phase_q16);
    hash = digest_mix(hash, mission->numeric_roll_value_role);
    hash = digest_mix(hash, mission->numeric_roll_changed_slot_count);
    hash = digest_mix(hash, mission->numeric_roll_glyph_node_count);
    hash = digest_mix(hash, mission->provider_health_color_active);
    hash = digest_mix(hash, mission->provider_health_color_token_id);
    hash = digest_mix(hash, mission->provider_health_color_generation);
    hash = digest_mix(hash, mission->provider_health_color_phase_q16);
    hash = digest_mix(hash, mission->provider_health_color_rgb);
    hash = digest_mix(hash, (uint32_t)mission->selection_y);
    hash = digest_mix(hash, mission->selection_color_rgb);
    for(uint8_t index = 0U; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        hash = digest_mix(hash, mission->row_focus_mix_q16[index]);
    }
    hash = digest_mix(hash, mission->scroll_progress_q16);
    hash = digest_mix(hash, detail->scroll_progress_q16);
    hash = digest_mix(hash, detail->waiting_selection_progress_q16);
    hash = digest_mix(hash, detail->waiting_selection_active);
    hash = digest_mix(hash, (uint32_t)detail->waiting_selection_y);
    hash = digest_mix(hash, detail->waiting_selected_option_id);
    hash = digest_mix(hash, detail->waiting_content_active);
    hash = digest_mix(hash, detail->waiting_content_phase);
    hash = digest_mix(hash, detail->waiting_content_bound_id);
    hash = digest_mix(hash, detail->waiting_content_target_id);
    hash = digest_mix(hash, detail->waiting_content_generation);
    hash = digest_mix(hash, (uint32_t)detail->waiting_content_y);
    hash = digest_mix(hash, (uint8_t)detail->waiting_content_direction);
    hash = digest_mix(hash, detail->waiting_content_opa);
    hash = digest_mix(hash, detail->content_transition_active);
    hash = digest_mix(hash, detail->content_transition_phase);
    hash = digest_mix(hash, detail->activity_dot_count);
    hash = digest_mix(hash, renderer->logical_controller_count);
    hash = digest_mix(hash, renderer->periodic_controller_count);
    hash = digest_mix(hash, renderer->animated_node_count);
    return hash;
}

uint64_t sv_dashboard_lvgl_digest(const sv_dashboard_lvgl_t *renderer)
{
    if(renderer == NULL || !renderer->initialized) return 0U;
    sv_dashboard_lvgl_mission_board_inspection_t mission = {0};
    sv_dashboard_lvgl_detail_page_inspection_t detail = {0};
    if(!sv_dashboard_lvgl_mission_board_page_inspect(
           &renderer->mission_board, &mission) ||
       !sv_dashboard_lvgl_detail_page_inspect(
           &renderer->detail, &detail)) return 0U;
    uint64_t hash = UINT64_C(1469598103934665603);
    hash = digest_mix(hash, renderer->page);
    hash = digest_mix(hash, renderer->revision);
    hash = digest_mix(hash, motion_digest_from_inspection(
        renderer, &mission, &detail));
    hash = digest_mix(hash, mission.focus_index);
    hash = digest_mix(hash, mission.window_start);
    hash = digest_mix(hash, mission.task_count);
    hash = digest_mix(hash, mission.token_expanded);
    hash = digest_mix(hash, renderer->diagnostics.revision);
    hash = digest_mix(hash, detail.surface);
    hash = digest_mix(hash, (uint32_t)detail.scrollbar_thumb_y);
    hash = digest_mix(hash, (uint32_t)detail.scrollbar_thumb_height);
    hash = digest_mix(hash, (uint32_t)detail.root_x);
    hash = digest_mix(
        hash,
        (uint32_t)lv_obj_get_x(
            sv_dashboard_lvgl_diagnostics_page_root(&renderer->diagnostics)));
    hash = digest_mix(hash, (uint32_t)mission.viewport_y);
    hash = digest_mix(hash, (uint32_t)mission.provider_width);
    hash = digest_mix(hash, (uint32_t)mission.provider_height);
    hash = digest_mix(hash, (uint32_t)mission.track_y);
    hash = digest_mix(hash, (uint32_t)detail.track_y);
    for(uint8_t i = 0U; i < mission.task_count; ++i) {
        hash = digest_mix(hash, mission.row_task_id[i]);
    }
    return hash;
}
