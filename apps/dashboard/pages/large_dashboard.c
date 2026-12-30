#include "large_dashboard.h"
#include "slashvibe_hostlink_navigation.h"
#include "slashvibe_hostlink.h"
#include "hostlink/input_report.h"
#include "slashvibe_hostlink_interaction_action.h"
#include "slashvibe_hostlink_local_navigation.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"

#include "slashvibe_dashboard_action.h"
#include "slashvibe_dashboard_controller.h"
#include "slashvibe_dashboard_core_presenter.h"
#include "slashvibe_dashboard_input.h"
#include "slashvibe_dashboard_joystick_hold.h"
#include "slashvibe_dashboard_lvgl_adapter.h"
#include "slashvibe_dashboard_page.h"
#include "slashvibe_dashboard_ui_executor.h"
#include "slashvibe_voice_aurora_runtime.h"

static const char *TAG = "large_dashboard";

#if CONFIG_SLASHVIBE_UI_REDUCED_MOTION
static const bool k_reduced_motion = true;
#else
static const bool k_reduced_motion = false;
#endif

static sv_dashboard_controller_t s_dashboard;
static sv_dashboard_state_t *s_state;
static sv_dashboard_render_state_t *s_render_state;
static sv_dashboard_ui_executor_t s_ui_executor;
static sv_dashboard_lvgl_adapter_t s_shared_renderer;
static void *s_renderer_storage;
static sv_dashboard_joystick_hold_t s_joystick_hold;
static bool s_core_ready;
static bool s_remote_requires_center;
enum { WAITING_RESULT_TIMEOUT_MS = 8000 };
/* Time integration for the Host focus slide while a direction is held. */
static uint32_t s_host_focus_last_ms;
static uint32_t s_host_focus_remainder;
static uint32_t s_submission_sequence;
static uint32_t s_submission_started_ms;
static sv_local_navigation_snapshot_t s_local_navigation;
static bool s_local_requires_center;
static uint32_t s_last_joystick_sample_key;
static large_dashboard_focus_window_request_t s_focus_window_request;
static void *s_focus_window_request_ctx;
static large_dashboard_focus_target_request_t s_focus_target_request;
static void *s_focus_target_request_ctx;

static void *dashboard_calloc(size_t size)
{
    void *memory = heap_caps_calloc(1U, size,
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return memory;
}

static void *dashboard_renderer_calloc(size_t size)
{
    const size_t alignment = sv_dashboard_lvgl_storage_alignment();
    void *memory = heap_caps_aligned_calloc(
        alignment, 1U, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return memory;
}

static void large_dashboard_cleanup(void)
{
    slashvibe_hostlink_waiting_context(0, 0, 0);
    if(s_submission_sequence) {
        slashvibe_hostlink_cancel_selection(s_submission_sequence);
    }
    s_submission_sequence = 0;
    slashvibe_hostlink_other_context(0,0,0,false,0);
    slashvibe_hostlink_navigation_present(0, UINT8_MAX, 0, 0, 0, 0);

    sv_dashboard_joystick_hold_stop(&s_joystick_hold);
    if(sv_dashboard_lvgl_adapter_is_initialized(&s_shared_renderer)) {
        sv_dashboard_lvgl_adapter_deinit(&s_shared_renderer);
    }
    memset(&s_ui_executor, 0, sizeof(s_ui_executor));
    if(s_renderer_storage != NULL) heap_caps_free(s_renderer_storage);
    if(s_render_state != NULL) heap_caps_free(s_render_state);
    if(s_state != NULL) heap_caps_free(s_state);
    s_renderer_storage = NULL;
    s_render_state = NULL;
    s_state = NULL;
    s_core_ready = false;
    s_local_navigation = (sv_local_navigation_snapshot_t){0};
    s_local_requires_center = false;
    s_remote_requires_center = false;
    s_last_joystick_sample_key = 0;
}

static large_dashboard_page_t page_from_core(sv_dashboard_core_page_t page)
{
    switch(page) {
    case SV_DASHBOARD_CORE_PAGE_DETAIL:
        return LARGE_DASHBOARD_PAGE_DETAIL;
    case SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS:
        return LARGE_DASHBOARD_PAGE_DIAGNOSTICS;
    case SV_DASHBOARD_CORE_PAGE_LIST:
    case SV_DASHBOARD_CORE_PAGE_COUNT:
    default:
        return LARGE_DASHBOARD_PAGE_LIST;
    }
}

static sv_dashboard_core_page_t page_to_core(large_dashboard_page_t page)
{
    switch(sv_dashboard_page_normalize(page)) {
    case LARGE_DASHBOARD_PAGE_DETAIL:
        return SV_DASHBOARD_CORE_PAGE_DETAIL;
    case LARGE_DASHBOARD_PAGE_DIAGNOSTICS:
        return SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS;
    case LARGE_DASHBOARD_PAGE_LIST:
    case LARGE_DASHBOARD_PAGE_TOKEN:
    case LARGE_DASHBOARD_PAGE_COUNT:
    default:
        return SV_DASHBOARD_CORE_PAGE_LIST;
    }
}

static const sv_host_task_t *current_detail_task(void)
{
    if(!s_core_ready || s_state->page != SV_DASHBOARD_CORE_PAGE_DETAIL) return NULL;
    return sv_app_workspace_task_at(&s_state->workspace, sv_dashboard_state_detail_index(s_state));
}

static bool voice_owns_keys(const sv_host_task_t *task)
{
    const sv_app_voice_overlay_t *voice = &s_state->workspace.voice_overlay;
    return slashvibe_hostlink_recording_active() ||
           (voice->present && voice->phase != SV_HOST_VOICE_NONE) ||
           (task && task->voice_phase != SV_HOST_VOICE_NONE);
}

static uint8_t other_index(const sv_host_task_t *task)
{
    if(task && task->waiting.has_waiting) {
        for(uint8_t i = 0; i < task->waiting.option_count && i < SV_HOST_MAX_WAITING_OPTIONS; ++i) {
            if(task->waiting.options[i].kind == SV_HOST_WAITING_OPTION_OTHER) return i;
        }
    }
    return UINT8_MAX;
}

static void publish_navigation_context(void)
{
    if(!s_core_ready) return;
    const bool detail = s_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL;
    uint8_t focus = detail ? sv_dashboard_state_detail_index(s_state) :
                             sv_dashboard_state_focus_index(s_state);
    const sv_host_task_t *task = detail ? sv_app_workspace_task_at(&s_state->workspace, focus) : NULL;
    const uint32_t physical[] = {0, LV_KEY_LEFT, LV_KEY_RIGHT, LV_KEY_UP, LV_KEY_DOWN};
    uint8_t up = SV_INPUT_JOYSTICK_UP, down = SV_INPUT_JOYSTICK_DOWN;
    for(uint8_t i = 1; i <= 4; ++i) {
        uint32_t logical = sv_dashboard_input_map_key(&s_dashboard.joystick_mapping, physical[i]);
        if(logical == LV_KEY_UP) up = i;
        if(logical == LV_KEY_DOWN) down = i;
    }
    slashvibe_hostlink_scroll_directions(up, down);
    slashvibe_hostlink_navigation_present((uint8_t)page_from_core(s_state->page),
        focus, sv_app_workspace_count(&s_state->workspace),
        sv_dashboard_ui_executor_list_scroll_y(&s_ui_executor, &s_dashboard),
        task ? task->task_id : 0, task ? task->sequence : 0);
    bool waiting = task && task->waiting.question_total > 0U &&
        (task->state == SV_HOST_TASK_INPUT || task->state == SV_HOST_TASK_APPROVE);
    slashvibe_hostlink_waiting_context(waiting ? task->task_id : 0,
        waiting ? task->waiting.waiting_id : 0, waiting ? 0x06U : 0);
    uint8_t other = other_index(task);
    bool focused = other != UINT8_MAX &&
        s_state->detail_interaction.waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
        s_state->detail_interaction.selected_option_index == other &&
        !s_state->waiting_submission.pending && !s_dashboard.host_session_return_pending &&
        !task->waiting.completing_on_mac;
    /* Keep an adopted round when the cursor leaves Other. Opening a round
     * requires focus, but the first press on a single-choice Other need not check it first. */
    if(!focused && other != UINT8_MAX &&
       !(s_state->detail_interaction.checked_options & (1u << other))) {
        other = UINT8_MAX;
    }
    slashvibe_hostlink_other_context(other != UINT8_MAX ? task->task_id : 0,
        other != UINT8_MAX ? task->waiting.waiting_id : 0,
        other != UINT8_MAX ? task->waiting.options[other].option_id : 0, focused, s_state->detail_interaction.adopted_dictation_round);
}

static bool present_and_execute(void)
{
    /* Retire an unsent answer when a snapshot replaces its question or the user leaves. */
    if(s_submission_sequence && !s_state->waiting_submission.pending) {
        slashvibe_hostlink_cancel_selection(s_submission_sequence);
        s_submission_sequence = 0;
    }
    bool intent_rejected = false;
    bool applied = s_core_ready &&
                   sv_dashboard_core_present(s_state, s_render_state) &&
                   sv_dashboard_ui_executor_apply(&s_ui_executor,
                                                  &s_dashboard,
                                                  s_render_state);
    if(!applied) {
        uint32_t rejected_sequence = 0U;
        if(sv_dashboard_ui_executor_take_detail_intent_failure(
               &s_ui_executor, &rejected_sequence)) {
            intent_rejected = true;
            s_state->detail_interaction.submission_failed = true;
            sv_dashboard_action_t rejection =
                sv_dashboard_action_detail_intent_rejected(
                    rejected_sequence);
            if(sv_dashboard_reduce(s_state, &rejection)) {
                applied = sv_dashboard_core_present(
                              s_state, s_render_state) &&
                          sv_dashboard_ui_executor_apply(
                              &s_ui_executor, &s_dashboard, s_render_state);
            }
        }
    }
#if CONFIG_SLASHVIBE_VOICE_AURORA_ENABLE
    if(applied) {
        slashvibe_voice_aurora_runtime_present(s_render_state, lv_tick_get());
    }
#endif
    if(applied) {
        const sv_dashboard_waiting_submission_t *pending = &s_state->waiting_submission;
        if(!pending->pending) {
            s_submission_sequence = 0;
        } else if(pending->sequence != s_submission_sequence) {
            s_submission_sequence = pending->sequence;
            s_submission_started_ms = lv_tick_get();
        }
        publish_navigation_context();
    }
    return applied && !intent_rejected;
}

static bool present_and_sync_detail_bounds(void)
{
    if(!present_and_execute()) return false;
    if(s_state->page != SV_DASHBOARD_CORE_PAGE_DETAIL) return true;

    sv_detail_interaction_bounds_t bounds = {0};
    if(!sv_dashboard_ui_executor_get_detail_bounds(
           &s_ui_executor, &s_dashboard, &bounds)) {
        return false;
    }
    sv_dashboard_action_t sync =
        sv_dashboard_action_detail_bounds_changed(bounds);
    if(!sv_dashboard_reduce(s_state, &sync)) return true;
    return present_and_execute();
}

static bool list_ready_for_hold(void)
{
    return s_core_ready && s_state->page == SV_DASHBOARD_CORE_PAGE_LIST &&
           !s_state->token_expanded &&
           sv_dashboard_state_focus_index(s_state) != UINT8_MAX;
}

static bool open_detail_requested(void)
{
    return s_core_ready && s_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL &&
        s_dashboard.host_session_return_pending &&
        s_state->detail_task_id == s_dashboard.pending_host_session_task_id;
}

static bool remote_browsing_requested(void)
{
    return open_detail_requested() &&
           slashvibe_hostlink_host_controls(s_dashboard.pending_host_session_task_id, s_dashboard.open_sequence);
}

static void sync_navigation_session(void)
{
    const sv_local_navigation_snapshot_t snapshot = slashvibe_hostlink_local_navigation();
    if(snapshot.revision != s_local_navigation.revision) {
        /* The transition between sessions immediately stops the local inertia; the direction that has been held must be released by retracting it before the local can be re-driven. */
        sv_dashboard_joystick_hold_stop(&s_joystick_hold);
        s_local_requires_center = s_last_joystick_sample_key != 0;
        s_local_navigation = snapshot;
    }
}

static bool local_vertical_allowed(void)
{
    sync_navigation_session();
    return !s_local_requires_center && !remote_browsing_requested();
}

static bool detail_ready_for_scroll_hold(void)
{
    if(!s_core_ready || s_state->page != SV_DASHBOARD_CORE_PAGE_DETAIL) {
        return false;
    }
    if(sv_dashboard_ui_executor_detail_input_blocked(&s_ui_executor)) {
        return false;
    }
    uint8_t detail_index = sv_dashboard_state_detail_index(s_state);
    const sv_host_task_t *task = sv_app_workspace_task_at(
        &s_state->workspace, detail_index);
    return task != NULL;
}

static bool hold_context_ready(void)
{
    return sv_dashboard_joystick_hold_is_scroll(&s_joystick_hold) ?
           detail_ready_for_scroll_hold() : list_ready_for_hold();
}

static void note_user_activity(uint32_t now_ms)
{
    if(!s_core_ready) return;
    sv_dashboard_action_t activity = {
        .kind = SV_DASHBOARD_ACTION_USER_ACTIVITY,
        .value.now_ms = now_ms,
    };
    (void)sv_dashboard_reduce(s_state, &activity);
}

static bool apply_action(const sv_dashboard_action_t *action)
{
    if(!s_core_ready || action == NULL) {
        return false;
    }
    const uint64_t old_focus = s_state->focus_task_id;
    const bool old_focus_override = s_state->focus_override_active;
    const bool was_open = open_detail_requested();
    const bool was_remote = remote_browsing_requested();
    const bool was_holding = sv_dashboard_joystick_hold_is_active(&s_joystick_hold);
    const bool was_detail =
        s_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL;
    const uint8_t old_other = other_index(current_detail_task());
    const uint8_t old_choices = s_state->detail_interaction.checked_options;
    if(!sv_dashboard_reduce(s_state, action)) return false;
    if(action->kind == SV_DASHBOARD_ACTION_DETAIL_INPUT && old_other != UINT8_MAX &&
       (old_choices & (1U << old_other)) &&
       !(s_state->detail_interaction.checked_options & (1U << old_other))) {
        /* A late transcript must not re-check an option the user just cleared. */
        slashvibe_hostlink_other_context(0, 0, 0, false, 0);
    }
    /* Even if the target is in the current window, the user's selection will be synced to the cache anchor point.
     * When new tasks are inserted or extruded, the next projection must still include this task_id. */
    if(action->kind != SV_DASHBOARD_ACTION_SNAPSHOT_CHANGED &&
       s_state->page == SV_DASHBOARD_CORE_PAGE_LIST &&
       s_state->workspace.task_catalog.count > 0U &&
       s_state->focus_task_id != old_focus && s_focus_target_request != NULL &&
       s_state->return_focus_task_id == 0U) {
        s_state->return_focus_task_id = s_state->focus_task_id;
        s_state->pending_focus_task_id = s_state->focus_task_id;
    }
    bool focus_resolved = true;
    if(s_state->return_focus_task_id != 0U && s_focus_target_request != NULL) {
        const uint64_t target_id = s_state->return_focus_task_id;
        const sv_app_workspace_t *workspace = NULL;
        sv_task_read_state_t reading;
        sv_dashboard_state_read_state(s_state, &reading);
        focus_resolved = s_focus_target_request(target_id, &reading, &workspace, s_focus_target_request_ctx);
        if(focus_resolved && workspace != NULL) {
            sv_dashboard_action_t snapshot = sv_dashboard_action_snapshot(workspace);
            (void)sv_dashboard_reduce(s_state, &snapshot);
            focus_resolved = s_state->focus_task_id == target_id &&
                             sv_dashboard_state_focus_index(s_state) != UINT8_MAX;
        } else {
            focus_resolved = false;
        }
        if(!focus_resolved) {
            ESP_LOGW(TAG, "Global return focus unavailable task=%llu", (unsigned long long)target_id);
            s_state->pending_focus_task_id = 0U;
            s_state->auto_focus_task_id = 0U;
            s_state->last_input_ms = s_state->clock_ms;
            if(sv_dashboard_state_task_index(s_state, old_focus) != UINT8_MAX) {
                s_state->focus_task_id = old_focus;
                s_state->focus_override_active = old_focus_override;
            }
        }
        s_state->return_focus_task_id = 0U;
    }
    if(was_open && open_detail_requested() &&
       action->kind == SV_DASHBOARD_ACTION_SNAPSHOT_CHANGED) {
        const sv_host_task_t *task = current_detail_task();
        /* A takeover is bound to the question on which it was requested.
         * Do not let a delayed OPEN of the same task own the next question. */
        const uint64_t waiting = task && task->waiting.has_waiting ? task->waiting.waiting_id : 0;
        if(!task || s_dashboard.pending_host_session_waiting_id != waiting ||
           task->waiting.completing_on_mac) {
            sv_dashboard_controller_request_host_session_return(&s_dashboard);
            sv_detail_interaction_set_host_session(&s_state->detail_interaction, false);
        }
    }
    const bool entering_detail = !was_detail &&
        s_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL;
    bool applied = entering_detail ? present_and_sync_detail_bounds() :
                                     present_and_execute();
    if(!was_remote && remote_browsing_requested()) {
        s_remote_requires_center = was_holding || s_last_joystick_sample_key != 0;
    }
    if(was_open && !open_detail_requested()) {
        sv_dashboard_controller_request_host_session_return(&s_dashboard);
    }
    /* The content switch access control will only be visible after it is presented; stop the old hold to avoid continued cross-content identity.
     * Operation. The List/Detail transition itself no longer triggers this access control. */
    const bool input_blocked =
        sv_dashboard_ui_executor_detail_input_blocked(&s_ui_executor);
    if(was_detail != (s_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL) ||
       !hold_context_ready() || input_blocked) {
        sv_dashboard_joystick_hold_stop(&s_joystick_hold);
    }
    return applied && focus_resolved;
}

static bool action_sink(const sv_dashboard_action_t *action, void *user_ctx)
{
    (void)user_ctx;
    return apply_action(action);
}

static large_dashboard_focus_window_result_t request_focus_window(
    int8_t direction);
static bool move_list_focus(sv_dashboard_action_kind_t kind,
                            int8_t direction);

static bool handle_local_input(sv_dashboard_local_input_t input)
{
    if(input != SV_DASHBOARD_LOCAL_INPUT_BACK &&
       sv_dashboard_ui_executor_detail_input_blocked(&s_ui_executor)) {
        return false;
    }
    switch(input) {
    case SV_DASHBOARD_LOCAL_INPUT_BACK:
        return apply_action(&(sv_dashboard_action_t) {
            .kind = SV_DASHBOARD_ACTION_BACK,
        });
    default:
        break;
    }

    switch(s_state->page) {
    case SV_DASHBOARD_CORE_PAGE_LIST:
        if(input == SV_DASHBOARD_LOCAL_INPUT_FOCUS_PREV) {
            if(s_state->workspace.task_catalog.count > 0U && s_focus_target_request != NULL) {
                return move_list_focus(SV_DASHBOARD_ACTION_FOCUS_PREV, -1);
            }
            const bool viewport_at_top = large_dashboard_get_scroll_y() == 0;
            if(viewport_at_top && large_dashboard_get_focus() == 0U) {
                large_dashboard_focus_window_result_t result =
                    request_focus_window(-1);
                if(result == LARGE_DASHBOARD_FOCUS_WINDOW_SHIFTED) return true;
                if(result == LARGE_DASHBOARD_FOCUS_WINDOW_UNAVAILABLE) return false;
            }
            sv_dashboard_action_t action =
                sv_dashboard_action_list_up(viewport_at_top);
            return apply_action(&action);
        }
        if(input == SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT) {
            if(s_state->token_expanded) {
                return apply_action(&(sv_dashboard_action_t) {
                    .kind = SV_DASHBOARD_ACTION_TOKEN_COLLAPSE,
                });
            }
            return move_list_focus(SV_DASHBOARD_ACTION_FOCUS_NEXT, 1);
        }
        if(input == SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL) {
            return apply_action(&(sv_dashboard_action_t) {
                .kind = SV_DASHBOARD_ACTION_OPEN_DETAIL,
            });
        }
        return false;
    case SV_DASHBOARD_CORE_PAGE_DETAIL: {
        sv_detail_input_t detail_input;
        if(input == SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP) {
            detail_input = SV_DETAIL_INPUT_UP;
        } else if(input == SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN) {
            detail_input = SV_DETAIL_INPUT_DOWN;
        } else if(input == SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) {
            detail_input = SV_DETAIL_INPUT_ENTER;
        } else if(input == SV_DASHBOARD_LOCAL_INPUT_DETAIL_RIGHT) {
            detail_input = SV_DETAIL_INPUT_RIGHT;
        } else {
            return false;
        }
        sv_detail_interaction_bounds_t bounds = {0};
        (void)sv_dashboard_ui_executor_get_detail_bounds(
            &s_ui_executor, &s_dashboard, &bounds);
        sv_dashboard_action_t action =
            sv_dashboard_action_detail_input(detail_input, bounds);
        return apply_action(&action);
    }
    case SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS:
    case SV_DASHBOARD_CORE_PAGE_COUNT:
    default:
        return false;
    }
}

static void shared_renderer_input(sv_dashboard_local_input_t input,
                                  void *user_data)
{
    (void)user_data;
    if(!s_core_ready) return;
    (void)handle_local_input(input);
}

static large_dashboard_focus_window_result_t request_focus_window(int8_t direction)
{
    uint8_t count = s_core_ready ? sv_app_workspace_count(&s_state->workspace) : 0U;
    /* The Legacy window scrolls by the original boundaries; the catalog path uses the global display order. */
    const sv_host_task_t *task = count > 0U ?
        sv_dashboard_state_source_task_at(s_state, direction > 0 ? count - 1U : 0U) : NULL;
    if(task == NULL || s_focus_window_request == NULL) {
        return LARGE_DASHBOARD_FOCUS_WINDOW_UNAVAILABLE;
    }

    uint64_t target_task_id = 0U;
    large_dashboard_focus_window_result_t result =
        s_focus_window_request(task->task_id, direction,
                               &target_task_id,
                               s_focus_window_request_ctx);
    if(result != LARGE_DASHBOARD_FOCUS_WINDOW_SHIFTED) return result;
    if(target_task_id == 0U || target_task_id == task->task_id) {
        return LARGE_DASHBOARD_FOCUS_WINDOW_UNAVAILABLE;
    }
    sv_dashboard_action_t target =
        sv_dashboard_action_focus_window_target(target_task_id);
    return apply_action(&target) ? LARGE_DASHBOARD_FOCUS_WINDOW_SHIFTED :
                                  LARGE_DASHBOARD_FOCUS_WINDOW_UNAVAILABLE;
}

static bool move_list_focus(sv_dashboard_action_kind_t kind, int8_t direction)
{
    if(list_ready_for_hold() && s_state->workspace.task_catalog.count > 0U &&
       s_focus_target_request != NULL) {
        uint64_t target = sv_dashboard_state_neighbor_task(s_state, direction);
        if(target == 0U) return false;
        uint8_t index = sv_dashboard_state_task_index(s_state, target);
        /* Refill either cache edge to retain a context row ahead of focus. */
        uint8_t count = sv_app_workspace_count(&s_state->workspace);
        bool cache_edge = direction < 0 ? index == 0U : index + 1U >= count;
        sv_dashboard_action_t action = index != UINT8_MAX && !cache_edge ? sv_dashboard_action_focus_set(index) :
            (sv_dashboard_action_t){.kind = SV_DASHBOARD_ACTION_FOCUS_GLOBAL_TARGET,
                                    .value.focus_task_id = target};
        return apply_action(&action);
    }
    sv_dashboard_action_t action = sv_dashboard_action_simple(kind);
    if(apply_action(&action)) return true;
    if(!list_ready_for_hold()) return false;
    uint8_t focus = sv_dashboard_state_focus_index(s_state);
    uint8_t count = sv_app_workspace_count(&s_state->workspace);
    bool at_edge = direction > 0 ? focus + 1U >= count : focus == 0U;
    return at_edge && request_focus_window(direction) ==
                      LARGE_DASHBOARD_FOCUS_WINDOW_SHIFTED;
}

const char *large_dashboard_page_name(large_dashboard_page_t page)
{
    return sv_dashboard_page_name(page);
}

void large_dashboard_set_focus_window_request(
    large_dashboard_focus_window_request_t request,
    void *user_ctx)
{
    s_focus_window_request = request;
    s_focus_window_request_ctx = user_ctx;
}

void large_dashboard_set_focus_target_request(
    large_dashboard_focus_target_request_t request, void *user_ctx)
{
    s_focus_target_request = request;
    s_focus_target_request_ctx = user_ctx;
}

bool large_dashboard_create(lv_obj_t *parent)
{
    (void)TAG;
    if(s_core_ready) {
        ESP_LOGE(TAG, "Ignoring duplicate dashboard create");
        return false;
    }

    if(s_state == NULL) s_state = dashboard_calloc(sizeof(*s_state));
    if(s_render_state == NULL) {
        s_render_state = dashboard_calloc(sizeof(*s_render_state));
    }
    if(s_renderer_storage == NULL) {
        s_renderer_storage = dashboard_renderer_calloc(
            sv_dashboard_lvgl_storage_size());
    }
    s_core_ready = s_state != NULL && s_render_state != NULL &&
                   s_renderer_storage != NULL;
    if(!s_core_ready) {
        ESP_LOGE(TAG, "Dashboard core allocation failed state=%p render=%p",
                 (void *)s_state, (void *)s_render_state);
        large_dashboard_cleanup();
        return false;
    }

    sv_dashboard_controller_init(&s_dashboard);
#if CONFIG_SLASHVIBE_VOICE_AURORA_ENABLE
    slashvibe_voice_aurora_runtime_set_motion_enabled(
        !k_reduced_motion);
#endif
    sv_dashboard_lvgl_adapter_config_t renderer_config = {
        .parent = parent,
        .renderer_storage = s_renderer_storage,
        .renderer_storage_size = sv_dashboard_lvgl_storage_size(),
        .reduced_motion = k_reduced_motion,
        .input_cb = shared_renderer_input,
    };
    if(!sv_dashboard_lvgl_adapter_init(&s_shared_renderer,
                                       &renderer_config)) {
        ESP_LOGE(TAG, "Shared dashboard renderer initialization failed");
        large_dashboard_cleanup();
        return false;
    }
    if(!sv_dashboard_ui_executor_init_shared(&s_ui_executor,
                                             &s_shared_renderer)) {
        ESP_LOGE(TAG, "Shared dashboard UI executor initialization failed");
        large_dashboard_cleanup();
        return false;
    }

    sv_dashboard_joystick_hold_stop(&s_joystick_hold);

    sv_dashboard_state_init(s_state, SV_APP_CONNECTION_DISCONNECTED);
    sv_dashboard_render_state_init(s_render_state);
    sv_dashboard_controller_set_action_sink(&s_dashboard, action_sink, NULL);
    if(!present_and_execute()) {
        ESP_LOGE(TAG, "Initial dashboard render failed");
        large_dashboard_cleanup();
        return false;
    }
    return true;
}

void large_dashboard_set_workspace(const sv_app_workspace_t *workspace)
{
    sv_dashboard_action_t action = sv_dashboard_action_snapshot(workspace);
    if(!apply_action(&action)) return;

    sv_detail_interaction_bounds_t bounds = {0};
    int32_t rebase_delta = 0;
    if(sv_dashboard_ui_executor_get_detail_bounds(
           &s_ui_executor, &s_dashboard, &bounds)) {
        sv_dashboard_action_t sync =
            sv_dashboard_ui_executor_take_detail_history_rebase(
                &s_ui_executor, &rebase_delta) ?
                sv_dashboard_action_detail_history_rebase(
                    rebase_delta, bounds) :
                sv_dashboard_action_detail_bounds_changed(bounds);
        (void)apply_action(&sync);
    }
}

bool large_dashboard_rebind_snapshot_sequence(uint64_t snapshot_sequence)
{
    bool rebound = s_core_ready && sv_dashboard_state_rebind_snapshot_sequence(s_state, snapshot_sequence);
    if(rebound) publish_navigation_context();
    return rebound;
}

/* Consume the latest matched result on the sole UI task, including before
 * KEY2 is interpreted when input and transcription arrive in the same tick. */
static void sync_other_dictation(void)
{
    static sv_other_update_t update;
    if(!s_core_ready || !slashvibe_hostlink_take_other(&update) ||
       s_state->page != SV_DASHBOARD_CORE_PAGE_DETAIL) return;
    const sv_host_task_t *task = sv_app_workspace_task_at(&s_state->workspace,
        sv_dashboard_state_detail_index(s_state));
    uint8_t index = other_index(task);
    if(index == UINT8_MAX || task->task_id != update.task || task->waiting.waiting_id != update.waiting ||
       task->waiting.options[index].option_id != update.option) return;
    sv_detail_interaction_t *view = &s_state->detail_interaction;
    if(update.phase != SV_OTHER_IDLE) {
        const uint8_t bit = (uint8_t)(1U << index);
        if(!(view->checked_options & bit)) {
            if(view->waiting_focus != SV_DETAIL_WAITING_OPTIONS ||
               view->selected_option_index != index || s_state->waiting_submission.pending) return;
            view->checked_options = task->waiting.question_type == 1 ? bit :
                                    (uint8_t)(view->checked_options | bit);
        }
    }
    view->other_listening = update.phase == SV_OTHER_LISTENING;
    view->other_failed = update.phase == SV_OTHER_FAILED;
    if(update.text_round) {
        memcpy(view->other_text, update.text, sizeof(view->other_text));
        view->adopted_dictation_round = update.text_round;
    } else if(update.phase == SV_OTHER_IDLE) {
        view->adopted_dictation_round = 0;
        view->other_text[0] = 0;
    }
    if(!++s_state->revision) ++s_state->revision;
    (void)present_and_sync_detail_bounds();
}

static void check_waiting_results(uint32_t now_ms)
{
    /* Submitting and opening a Mac session can overlap. Check the submission deadline
     * while the handoff is pending and while the Mac has control. */
    if(s_submission_sequence && s_state->waiting_submission.pending &&
       (int32_t)(now_ms - s_submission_started_ms) >= WAITING_RESULT_TIMEOUT_MS) {
        /* A lost response is not a rejection. Never replay an uncertain decision. */
        const uint32_t sequence = s_submission_sequence;
        slashvibe_hostlink_cancel_selection(sequence);
        sv_dashboard_action_t reject = sv_dashboard_action_detail_intent_rejected(sequence);
        s_state->detail_interaction.submission_unconfirmed = true;
        (void)apply_action(&reject);
    }

    if(!open_detail_requested()) {
        return;
    }
    const uint64_t task_id = s_dashboard.pending_host_session_task_id;
    const uint32_t sequence = s_dashboard.open_sequence;
    const sv_host_open_status_t status = slashvibe_hostlink_open_status(task_id, sequence);
    if(status == SV_HOST_OPEN_REJECTED) {
        slashvibe_hostlink_cancel_open(task_id, sequence);
        s_dashboard.host_session_return_pending = false;
        s_state->detail_interaction.submission_failed = true;
    } else if(status == SV_HOST_OPEN_TAKEN) {
        if(s_state->detail_interaction.host_session_active) {
            return;
        }
        sv_detail_interaction_set_host_session(&s_state->detail_interaction, true);
        /* A direction already held must return to CENTER first, as on the Mac. */
        s_remote_requires_center = s_last_joystick_sample_key != 0U;
    } else if(status == SV_HOST_OPEN_UNCONFIRMED || s_state->detail_interaction.host_session_active ||
              (int32_t)(now_ms - s_dashboard.open_started_ms) >= WAITING_RESULT_TIMEOUT_MS) {
        /* The Mac may have taken control before a short write or flush timeout.
         * Return control using the original operation ID. */
        sv_dashboard_controller_request_host_session_return(&s_dashboard);
        sv_detail_interaction_set_host_session(&s_state->detail_interaction, false);
        s_state->detail_interaction.submission_unconfirmed = true;
    } else {
        return;
    }
    if(!++s_state->revision) {
        ++s_state->revision;
    }
    (void)present_and_execute();
}

/* A question transition renders the new question on an animation tick, with no
 * new snapshot. Its first option can take the focus only after that frame. */
static void sync_question_bounds(void)
{
    sv_detail_interaction_bounds_t bounds = {0};
    if(s_state->page != SV_DASHBOARD_CORE_PAGE_DETAIL ||
       !sv_detail_interaction_awaits_question_bounds(&s_state->detail_interaction) ||
       !sv_dashboard_ui_executor_get_detail_bounds(&s_ui_executor, &s_dashboard, &bounds)) {
        return;
    }
    const sv_dashboard_action_t sync = sv_dashboard_action_detail_bounds_changed(bounds);
    (void)apply_action(&sync);
}

/* 0x2B host platform: name Windows when the host reports it, else Mac. */
static void sync_host_platform(void)
{
    const sv_app_host_platform_t platform =
        slashvibe_hostlink_get_host_platform() == SLASHVIBE_HOST_PLATFORM_WINDOWS ?
        SV_APP_HOST_PLATFORM_WINDOWS : SV_APP_HOST_PLATFORM_MAC;
    if(!sv_dashboard_state_set_host_platform(s_state, platform)) return;
    if(!++s_state->revision) ++s_state->revision;
    (void)present_and_execute();
}

/* Demo-only: while the Mac scrolls its window, a held Up or Down slides the
 * frame at a constant speed. The joystick reports edges only, so the tick
 * integrates the time a vertical direction stays held. No Mac scroll
 * position is read. */
static void slide_host_focus(void)
{
    const uint32_t now = lv_tick_get();
    uint32_t held = 0U;
    if(s_core_ready && s_last_joystick_sample_key != 0U && !s_remote_requires_center &&
       s_state->detail_interaction.host_session_active && remote_browsing_requested()) {
        held = sv_dashboard_input_map_key(&s_dashboard.joystick_mapping,
                                          s_last_joystick_sample_key);
    }
    uint32_t elapsed = now - s_host_focus_last_ms;
    s_host_focus_last_ms = now;
    if(held != LV_KEY_UP && held != LV_KEY_DOWN) {
        s_host_focus_remainder = 0U;
        return;
    }
    if(elapsed > SV_DASHBOARD_DETAIL_SCROLL_MAX_FRAME_MS) {
        elapsed = SV_DASHBOARD_DETAIL_SCROLL_MAX_FRAME_MS;
    }
    const uint32_t scaled = elapsed * SV_DETAIL_HOST_FOCUS_SPEED_PX_PER_SEC +
                            s_host_focus_remainder;
    s_host_focus_remainder = scaled % 1000U;
    const int32_t delta = (int32_t)(scaled / 1000U);
    if(delta == 0 || !sv_detail_interaction_move_host_focus(
           &s_state->detail_interaction, held == LV_KEY_UP ? -delta : delta)) {
        return;
    }
    if(!++s_state->revision) ++s_state->revision;
    (void)present_and_execute();
}

void large_dashboard_tick(uint32_t now_ms)
{
    sync_other_dictation();
    if(s_core_ready) sync_host_platform();
    if(s_core_ready) sync_question_bounds();
    uint32_t failed;
    bool missing_round, unconfirmed;
    if(s_core_ready && slashvibe_hostlink_take_selection_failure(&failed, &missing_round, &unconfirmed)) {
        if(missing_round && s_state->waiting_submission.pending && s_state->waiting_submission.sequence == failed) {
            s_state->detail_interaction.adopted_dictation_round = 0;
            s_state->detail_interaction.other_failed = true;
        }
        if(s_state->waiting_submission.pending && s_state->waiting_submission.sequence == failed) {
            s_state->detail_interaction.submission_failed = !missing_round && !unconfirmed;
            s_state->detail_interaction.submission_unconfirmed = unconfirmed;
        }
        sv_dashboard_action_t reject = sv_dashboard_action_detail_intent_rejected(failed);
        (void)apply_action(&reject);
    }
    if(s_core_ready) check_waiting_results(now_ms);
    if(!local_vertical_allowed()) sv_dashboard_joystick_hold_stop(&s_joystick_hold);
    if(s_core_ready) {
        if(sv_dashboard_joystick_hold_is_active(&s_joystick_hold) ||
           sv_dashboard_ui_executor_detail_input_blocked(&s_ui_executor)) {
            note_user_activity(now_ms);
        }
        sv_dashboard_action_t tick = {
            .kind = SV_DASHBOARD_ACTION_TICK,
            .value.now_ms = now_ms,
        };
        (void)apply_action(&tick);
    }
    if(remote_browsing_requested() && !local_vertical_allowed()) sv_dashboard_joystick_hold_stop(&s_joystick_hold);
    slide_host_focus();
#if CONFIG_SLASHVIBE_VOICE_AURORA_ENABLE
    slashvibe_voice_aurora_runtime_tick(now_ms);
#endif
    if(sv_dashboard_joystick_hold_is_scroll(&s_joystick_hold)) {
        uint32_t delta_y = 0U;
        if(!detail_ready_for_scroll_hold()) {
            large_dashboard_stop_joystick_hold();
        } else if(sv_dashboard_joystick_hold_take_scroll_delta(
                      &s_joystick_hold, now_ms, &delta_y)) {
            uint32_t mapped_key = sv_dashboard_input_map_key(
                &s_dashboard.joystick_mapping, s_joystick_hold.physical_key);
            int32_t signed_delta = mapped_key == LV_KEY_DOWN ?
                                   (int32_t)delta_y :
                                   mapped_key == LV_KEY_UP ?
                                   -(int32_t)delta_y : 0;
            sv_detail_interaction_bounds_t bounds = {0};
            if(signed_delta == 0 ||
               !sv_dashboard_ui_executor_get_detail_bounds(
                   &s_ui_executor, &s_dashboard, &bounds) ||
               !apply_action(&(sv_dashboard_action_t) {
                   .kind = SV_DASHBOARD_ACTION_DETAIL_SCROLL_BY,
                   .value.detail_scroll = {
                       .delta_y = signed_delta,
                       .bounds = bounds,
                   },
               })) {
                large_dashboard_stop_joystick_hold();
            }
        }
        sv_dashboard_ui_executor_tick(
            &s_ui_executor, &s_dashboard, s_render_state, now_ms);
        return;
    }

    uint32_t physical_key = 0U;
    if(s_core_ready && s_state->pending_focus_task_id != 0U) {
        sv_dashboard_ui_executor_tick(
            &s_ui_executor, &s_dashboard, s_render_state, now_ms);
        return;
    }
    if(sv_dashboard_joystick_hold_take_repeat(&s_joystick_hold,
                                               now_ms,
                                               &physical_key)) {
        uint64_t before = s_state->focus_task_id;
        uint64_t pending_before = s_state->pending_focus_task_id;
        if(!list_ready_for_hold() || !large_dashboard_handle_key(physical_key) ||
           !list_ready_for_hold() ||
           (s_state->focus_task_id == before &&
            s_state->pending_focus_task_id == pending_before)) {
            large_dashboard_stop_joystick_hold();
        }
    }
    sv_dashboard_ui_executor_tick(
        &s_ui_executor, &s_dashboard, s_render_state, now_ms);
}

void large_dashboard_stop_animations(void)
{
    if(!s_core_ready) return;

    sv_dashboard_joystick_hold_stop(&s_joystick_hold);
    sv_dashboard_ui_executor_stop_animations(&s_ui_executor);
}

const sv_app_workspace_t *large_dashboard_get_workspace(void)
{
    return s_core_ready ? &s_state->workspace : NULL;
}

uint32_t large_dashboard_map_joystick_key(uint32_t physical_key)
{
    return sv_dashboard_input_map_key(&s_dashboard.joystick_mapping, physical_key);
}

void large_dashboard_set_page(large_dashboard_page_t page)
{
    sv_dashboard_action_t action = page == LARGE_DASHBOARD_PAGE_TOKEN ?
        sv_dashboard_action_simple(SV_DASHBOARD_ACTION_TOKEN_EXPAND) :
        sv_dashboard_action_set_page(page_to_core(page));
    (void)apply_action(&action);
}

void large_dashboard_next_page(void)
{
    large_dashboard_set_page(sv_dashboard_page_next(large_dashboard_get_page()));
}

void large_dashboard_prev_page(void)
{
    large_dashboard_set_page(sv_dashboard_page_prev(large_dashboard_get_page()));
}

large_dashboard_page_t large_dashboard_get_page(void)
{
    return s_core_ready ? page_from_core(s_state->page) :
                          LARGE_DASHBOARD_PAGE_LIST;
}

void large_dashboard_focus_next(void)
{
    (void)move_list_focus(SV_DASHBOARD_ACTION_FOCUS_NEXT, 1);
}

void large_dashboard_focus_prev(void)
{
    (void)move_list_focus(SV_DASHBOARD_ACTION_FOCUS_PREV, -1);
}

void large_dashboard_focus_set(uint8_t index)
{
    sv_dashboard_action_t action = sv_dashboard_action_focus_set(index);
    (void)apply_action(&action);
}

uint8_t large_dashboard_get_focus(void)
{
    if(!s_core_ready) return UINT8_MAX;
    uint8_t index = s_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL ?
        sv_dashboard_state_detail_index(s_state) :
        sv_dashboard_state_focus_index(s_state);
    return index;
}

uint8_t large_dashboard_get_count(void)
{
    return s_core_ready ? sv_app_workspace_count(&s_state->workspace) : 0U;
}

const sv_host_task_t *large_dashboard_get_task(uint8_t index)
{
    return s_core_ready ?
        sv_app_workspace_task_at(&s_state->workspace, index) : NULL;
}

void large_dashboard_open_detail(void)
{
    sv_dashboard_action_t action =
        sv_dashboard_action_simple(SV_DASHBOARD_ACTION_OPEN_DETAIL);
    (void)apply_action(&action);
}

void large_dashboard_scroll_by(int32_t delta_y)
{
    if(s_core_ready && s_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        sv_detail_interaction_bounds_t bounds = {0};
        if(sv_dashboard_ui_executor_get_detail_bounds(
               &s_ui_executor, &s_dashboard, &bounds)) {
            sv_dashboard_action_t detail =
                sv_dashboard_action_detail_scroll(delta_y, bounds);
            (void)apply_action(&detail);
        }
        return;
    }
    sv_dashboard_action_t action = sv_dashboard_action_scroll(delta_y);
    (void)apply_action(&action);
}

static int32_t detail_scroll_position(void)
{
    if(s_state->detail_interaction.document_enabled) {
        return s_state->detail_interaction.document_scroll_y;
    }
    switch(s_state->detail_interaction.page) {
    case SV_DETAIL_PAGE_HISTORY:
        return s_state->detail_interaction.history_scroll_y;
    case SV_DETAIL_PAGE_CONTEXT:
        return s_state->detail_interaction.context_scroll_y;
    case SV_DETAIL_PAGE_MAIN:
    default:
        return s_state->detail_interaction.main_scroll_y;
    }
}

static int32_t detail_scroll_maximum(
    const sv_detail_interaction_bounds_t *bounds)
{
    if(bounds->document_enabled) return bounds->document_scroll_max;
    switch(s_state->detail_interaction.page) {
    case SV_DETAIL_PAGE_HISTORY:
        return bounds->history_scroll_max;
    case SV_DETAIL_PAGE_CONTEXT:
        return bounds->context_scroll_max;
    case SV_DETAIL_PAGE_MAIN:
    default:
        return bounds->main_scroll_max;
    }
}

static bool apply_detail_scroll_target(int32_t target)
{
    sv_detail_interaction_bounds_t bounds = {0};
    if(!s_core_ready || s_state->page != SV_DASHBOARD_CORE_PAGE_DETAIL ||
       !sv_dashboard_ui_executor_get_detail_bounds(
           &s_ui_executor, &s_dashboard, &bounds)) {
        return false;
    }
    int32_t current = detail_scroll_position();
    sv_dashboard_action_t action = sv_dashboard_action_detail_scroll(
        target - current, bounds);
    return apply_action(&action);
}

void large_dashboard_scroll_to_top(void)
{
    if(s_core_ready && s_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        (void)apply_detail_scroll_target(0);
        return;
    }
    sv_dashboard_action_t action =
        sv_dashboard_action_simple(SV_DASHBOARD_ACTION_SCROLL_TOP);
    (void)apply_action(&action);
}

void large_dashboard_scroll_to_bottom(void)
{
    if(s_core_ready && s_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        sv_detail_interaction_bounds_t bounds = {0};
        if(sv_dashboard_ui_executor_get_detail_bounds(
               &s_ui_executor, &s_dashboard, &bounds)) {
            (void)apply_detail_scroll_target(
                detail_scroll_maximum(&bounds));
        }
        return;
    }
    sv_dashboard_action_t action =
        sv_dashboard_action_simple(SV_DASHBOARD_ACTION_SCROLL_BOTTOM);
    (void)apply_action(&action);
}

int32_t large_dashboard_get_scroll_y(void)
{
    return sv_dashboard_ui_executor_list_scroll_y(&s_ui_executor,
                                                  &s_dashboard);
}

bool large_dashboard_get_detail_interaction(
    sv_detail_interaction_t *out_interaction)
{
    if(!s_core_ready || out_interaction == NULL ||
       s_state->page != SV_DASHBOARD_CORE_PAGE_DETAIL) {
        return false;
    }
    *out_interaction = s_state->detail_interaction;
    return true;
}

bool large_dashboard_get_detail_history_inspection(uint8_t *out_count,
                                                    int8_t *out_active_index)
{
    if(out_count == NULL || out_active_index == NULL || !s_core_ready ||
       s_state->page != SV_DASHBOARD_CORE_PAGE_DETAIL ||
       s_render_state == NULL ||
       s_render_state->detail_index >= SLASHVIBE_APP_MAX_TASKS) {
        return false;
    }
    if(!sv_dashboard_lvgl_adapter_detail_history_active_index(
           &s_shared_renderer, out_active_index)) {
        return false;
    }
    const sv_host_task_t *detail_task = sv_app_workspace_task_at(
        &s_render_state->workspace, s_render_state->detail_index);
    const slashvibe_working_history_t *history = detail_task != NULL ?
        (detail_task->prompt_history != NULL ? detail_task->prompt_history :
                                               detail_task->working_history) :
        NULL;
    *out_count = history != NULL ? history->count : 0U;
    return true;
}

bool large_dashboard_get_motion_inspection(
    large_dashboard_motion_inspection_t *out_inspection)
{
    if(!s_core_ready || out_inspection == NULL) return false;
    sv_dashboard_lvgl_adapter_motion_inspection_t inspection;
    if(!sv_dashboard_lvgl_adapter_inspect(&s_shared_renderer, &inspection)) {
        return false;
    }
    *out_inspection = (large_dashboard_motion_inspection_t) {
        .focus_index = inspection.focus_index,
        .selection_y = inspection.selection_y,
        .selection_transfer_active = inspection.selection_transfer_active,
        .focus_progress_q16 = inspection.focus_progress_q16,
        .page_progress_q16 = inspection.page_progress_q16,
        .logical_controller_count = inspection.logical_controller_count,
        .animated_node_count = inspection.animated_node_count,
        .motion_digest = inspection.motion_digest,
    };
    return true;
}

/* Return control to the Screen through the existing RETURN flow and stay on
 * the same Detail. */
static bool end_host_session(void)
{
    if(!open_detail_requested()) return false;
    sv_dashboard_controller_request_host_session_return(&s_dashboard);
    /* Before TAKEN, BACK would leave Detail instead of ending the handoff. */
    if(!s_state->detail_interaction.host_session_active) {
        return present_and_execute();
    }
    const sv_dashboard_action_t back = sv_dashboard_action_simple(SV_DASHBOARD_ACTION_BACK);
    return apply_action(&back);
}

bool large_dashboard_handle_source_switch(void)
{
    sync_other_dictation();
    return s_core_ready && end_host_session();
}

static bool large_dashboard_handle_logical_key(uint32_t key)
{
    sync_other_dictation();
    if(!s_core_ready) return false;
    if((key == LV_KEY_UP || key == LV_KEY_DOWN) && !local_vertical_allowed()) return true;
    note_user_activity(lv_tick_get());
    if(open_detail_requested()) {
        if(key == LV_KEY_LEFT || key == LV_KEY_ESC) {
            /* Left from a Mac session always returns to the same Detail. */
            sv_dashboard_joystick_hold_stop(&s_joystick_hold);
            return end_host_session();
        }
        if(key == LV_KEY_RIGHT || key == LV_KEY_ENTER) return true;
    }

    /* Back does not depend on the identity of the content being transferred, nor does it generate commits; even if the topic is changed or
     * The handoff should not continue, and the user should be allowed to exit immediately. The mouse wheel should not be stuck due to animation effects. */
    if(s_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL &&
       (key == LV_KEY_LEFT || key == LV_KEY_ESC)) {
        sv_dashboard_action_t back =
            sv_dashboard_action_simple(SV_DASHBOARD_ACTION_BACK);
        return apply_action(&back);
    }
    if(sv_dashboard_ui_executor_detail_input_blocked(&s_ui_executor)) {
        return false;
    }

    if(key == LV_KEY_ESC) {
        sv_dashboard_action_t action =
            sv_dashboard_action_simple(SV_DASHBOARD_ACTION_BACK);
        (void)apply_action(&action);
        return true;
    }

    switch(s_state->page) {
    case SV_DASHBOARD_CORE_PAGE_LIST:
        if(s_state->token_expanded && key == LV_KEY_RIGHT) {
            sv_dashboard_action_t collapse =
                sv_dashboard_action_simple(SV_DASHBOARD_ACTION_TOKEN_COLLAPSE);
            (void)apply_action(&collapse);
            return true;
        } else if(key == LV_KEY_UP) {
            if(s_state->workspace.task_catalog.count > 0U && s_focus_target_request != NULL) {
                return move_list_focus(SV_DASHBOARD_ACTION_FOCUS_PREV, -1);
            }
            bool viewport_at_top = large_dashboard_get_scroll_y() == 0;
            if(viewport_at_top && large_dashboard_get_focus() == 0U) {
                large_dashboard_focus_window_result_t result =
                    request_focus_window(-1);
                if(result == LARGE_DASHBOARD_FOCUS_WINDOW_SHIFTED) return true;
                if(result == LARGE_DASHBOARD_FOCUS_WINDOW_UNAVAILABLE) return false;
            }
            sv_dashboard_action_t list_up =
                sv_dashboard_action_list_up(viewport_at_top);
            (void)apply_action(&list_up);
            return true;
        } else if(key == LV_KEY_DOWN) {
            if(s_state->token_expanded) {
                sv_dashboard_action_t collapse =
                    sv_dashboard_action_simple(SV_DASHBOARD_ACTION_TOKEN_COLLAPSE);
                (void)apply_action(&collapse);
            } else {
                return move_list_focus(SV_DASHBOARD_ACTION_FOCUS_NEXT, 1);
            }
        } else if(key == LV_KEY_RIGHT) {
            large_dashboard_open_detail();
        } else if(key != LV_KEY_LEFT) {
            return false;
        }
        return true;
    case SV_DASHBOARD_CORE_PAGE_DETAIL:
        if(key == LV_KEY_LEFT) {
            sv_dashboard_action_t action =
                sv_dashboard_action_simple(SV_DASHBOARD_ACTION_BACK);
            (void)apply_action(&action);
            return true;
        }
        {
            sv_detail_input_t input;
            if(key == LV_KEY_UP) input = SV_DETAIL_INPUT_UP;
            else if(key == LV_KEY_DOWN) input = SV_DETAIL_INPUT_DOWN;
            else if(key == LV_KEY_ENTER) input = SV_DETAIL_INPUT_ENTER;
            else if(key == LV_KEY_RIGHT) input = SV_DETAIL_INPUT_RIGHT;
            else return false;
            sv_detail_interaction_bounds_t bounds = {0};
            (void)sv_dashboard_ui_executor_get_detail_bounds(
                &s_ui_executor, &s_dashboard, &bounds);
            sv_dashboard_action_t action =
                sv_dashboard_action_detail_input(input, bounds);
            return apply_action(&action);
        }
    case SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS:
        if(key != LV_KEY_RIGHT && key != LV_KEY_LEFT && key != LV_KEY_ESC) {
            return false;
        }
        {
            sv_dashboard_action_t action =
                sv_dashboard_action_simple(SV_DASHBOARD_ACTION_BACK);
            (void)apply_action(&action);
        }
        return true;
    case SV_DASHBOARD_CORE_PAGE_COUNT:
    default:
        return false;
    }
}

bool large_dashboard_handle_send(void)
{
    const sv_host_task_t *task = current_detail_task();
    if(!task || open_detail_requested() || voice_owns_keys(task)) return false;
    return large_dashboard_handle_logical_key(LV_KEY_ENTER);
}

bool large_dashboard_handle_skip(void)
{
    sync_other_dictation();
    const sv_host_task_t *task = current_detail_task();
    if(!task || open_detail_requested() || voice_owns_keys(task) ||
       s_state->detail_interaction.other_listening ||
       sv_dashboard_ui_executor_detail_input_blocked(&s_ui_executor)) {
        return false;
    }
    note_user_activity(lv_tick_get());
    sv_detail_interaction_bounds_t bounds = {0};
    (void)sv_dashboard_ui_executor_get_detail_bounds(&s_ui_executor, &s_dashboard, &bounds);
    if((task->state == SV_HOST_TASK_APPROVE || task->state == SV_HOST_TASK_INPUT) &&
       task->waiting.question_total > 0U && !task->waiting.can_skip &&
       !task->waiting.completing_on_mac && !s_state->waiting_submission.pending) {
        /* Leave a native-only prompt or approval pending. Skip never means Deny. */
        return large_dashboard_handle_logical_key(LV_KEY_LEFT);
    }
    if(!sv_detail_waiting_can_skip(task)) return false;
    sv_dashboard_action_t skip = sv_dashboard_action_detail_input(SV_DETAIL_INPUT_SKIP, bounds);
    return apply_action(&skip);
}

bool large_dashboard_handle_key(uint32_t physical_key)
{
    const uint32_t logical_key = large_dashboard_map_joystick_key(physical_key);
    return large_dashboard_handle_logical_key(logical_key);
}

static void stop_joystick_motion(void)
{

    sv_dashboard_joystick_hold_stop(&s_joystick_hold);
}

bool large_dashboard_start_joystick_hold_at(uint32_t physical_key, uint32_t sample_ms, bool has_time)
{
    note_user_activity(lv_tick_get());
    const uint32_t logical_key = large_dashboard_map_joystick_key(physical_key);
    const bool local_allowed = local_vertical_allowed();
    bool same_direction = s_last_joystick_sample_key == physical_key;
    s_last_joystick_sample_key = physical_key;
    /* State refreshes keep vertical scroll alive; horizontal navigation is
     * an edge. Replaying RIGHT would issue OpenHostSession every 200 ms. */
    if(same_direction && logical_key != LV_KEY_UP && logical_key != LV_KEY_DOWN)
        return true;
    if(remote_browsing_requested()) {
        if(!local_allowed) sv_dashboard_joystick_hold_stop(&s_joystick_hold);
        if(logical_key == LV_KEY_UP || logical_key == LV_KEY_DOWN) {
            if(sv_dashboard_ui_executor_detail_input_blocked(&s_ui_executor)) {

                return true;
            }
            if(s_remote_requires_center || !has_time) return true;
            if(!local_allowed) return true;
        }

    }
    if(logical_key == LV_KEY_UP || logical_key == LV_KEY_DOWN) {
        if(!local_allowed || (has_time && s_local_navigation.revision != 0U &&
           (int32_t)(sample_ms - s_local_navigation.changed_ms) <= 0)) return true;
    }
    if(detail_ready_for_scroll_hold()) {
        if(logical_key == LV_KEY_UP || logical_key == LV_KEY_DOWN) {
            /* Repeated direction reports are hold-state refreshes.  The edge
             * already performed the first scroll step; restarting it here
             * would inject a second action and make the physical input feel
             * sticky before continuous scrolling takes over. */
            if(sv_dashboard_joystick_hold_matches(
                   &s_joystick_hold, physical_key, true)) {
                return true;
            }
            if(!large_dashboard_handle_logical_key(logical_key) ||
               !detail_ready_for_scroll_hold()) {
                stop_joystick_motion();
                return false;
            }
            sv_dashboard_joystick_hold_start_scroll(&s_joystick_hold,
                                                     physical_key,
                                                     lv_tick_get());
            return true;
        }
    }
    if(!list_ready_for_hold()) {
        stop_joystick_motion();
        (void)large_dashboard_handle_logical_key(logical_key);
        s_last_joystick_sample_key = physical_key;
        return false;
    }
    if(sv_dashboard_joystick_hold_matches(
           &s_joystick_hold, physical_key, false)) {
        return true;
    }
    if(sv_dashboard_joystick_hold_is_active(&s_joystick_hold)) {
        /* A changed direction is a new edge.  Drop the old repeat schedule
         * before applying the new semantic focus action. */
        stop_joystick_motion();
    }
    uint64_t before = s_state->focus_task_id;
    uint64_t pending_before = s_state->pending_focus_task_id;
    if(!large_dashboard_handle_logical_key(logical_key) ||
       !list_ready_for_hold() ||
       (s_state->focus_task_id == before &&
        s_state->pending_focus_task_id == pending_before)) {
        stop_joystick_motion();
        return false;
    }
    sv_dashboard_joystick_hold_start(&s_joystick_hold,
                                     physical_key,
                                     lv_tick_get());
    return true;
}

void large_dashboard_stop_joystick_hold(void)
{
    sync_navigation_session();
    s_local_requires_center = false;
    s_remote_requires_center = false;
    s_last_joystick_sample_key = 0;

    sv_dashboard_joystick_hold_stop(&s_joystick_hold);
}

void large_dashboard_cancel_held_inputs(void)
{
    large_dashboard_stop_joystick_hold();

}

bool large_dashboard_start_joystick_hold(uint32_t physical_key)
{
    return large_dashboard_start_joystick_hold_at(physical_key, UINT32_MAX, false);
}
