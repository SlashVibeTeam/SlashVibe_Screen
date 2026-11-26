#include "slashvibe_dashboard_ui_executor.h"

#include <string.h>

#include "slashvibe_dashboard_lvgl_adapter.h"

enum {
    /* Use the production UI timer cadence as the motion clock. Duplicate
     * RenderState revisions advance retained controllers through the adapter's
     * motion-only path instead of re-projecting static text and geometry. */
    SV_DASHBOARD_UI_MOTION_FRAME_MS = 15,
};

static large_dashboard_page_t effective_page(
    const sv_dashboard_render_state_t *state)
{
    switch(state->page) {
    case SV_DASHBOARD_CORE_PAGE_DETAIL:
        if(state->detail_task_id == 0U) {
            return LARGE_DASHBOARD_PAGE_LIST;
        }
        /* The host may reorder cards between the input edge and this render.
         * Detail identity is task_id; an index is only a projection cache. */
        uint8_t count = sv_app_workspace_count(&state->workspace);
        for(uint8_t index = 0U; index < count; ++index) {
            if(state->workspace.tasks[index].task_id ==
               state->detail_task_id) {
                return LARGE_DASHBOARD_PAGE_DETAIL;
            }
        }
        return LARGE_DASHBOARD_PAGE_LIST;
    case SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS:
        return LARGE_DASHBOARD_PAGE_DIAGNOSTICS;
    case SV_DASHBOARD_CORE_PAGE_LIST:
    case SV_DASHBOARD_CORE_PAGE_COUNT:
    default:
        return LARGE_DASHBOARD_PAGE_LIST;
    }
}

bool sv_dashboard_ui_executor_init_shared(
    sv_dashboard_ui_executor_t *executor,
    sv_dashboard_lvgl_adapter_t *adapter)
{
    if(executor == NULL ||
       !sv_dashboard_lvgl_adapter_is_initialized(adapter)) {
        return false;
    }
    memset(executor, 0, sizeof(*executor));
    executor->shared_adapter = adapter;
    return true;
}

bool sv_dashboard_ui_executor_apply(sv_dashboard_ui_executor_t *executor,
                                    sv_dashboard_controller_t *controller,
                                    const sv_dashboard_render_state_t *render_state)
{
    if(executor == NULL || controller == NULL || render_state == NULL ||
       executor->shared_adapter == NULL) {
        return false;
    }
    if(executor->has_render_revision &&
       executor->last_render_revision == render_state->revision &&
       !executor->has_failed_detail_intent) {
        return true;
    }

    large_dashboard_page_t page = effective_page(render_state);
    if(page == LARGE_DASHBOARD_PAGE_LIST &&
       render_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        return false;
    }
    const bool returned_from_detail = executor->has_render_revision &&
        executor->last_page == LARGE_DASHBOARD_PAGE_DETAIL &&
        page == LARGE_DASHBOARD_PAGE_LIST;

    sv_dashboard_controller_observe_workspace(controller,
                                              &render_state->workspace);
    sv_dashboard_lvgl_adapter_render(executor->shared_adapter, render_state);
    if(page == LARGE_DASHBOARD_PAGE_DIAGNOSTICS) {
        sv_dashboard_lvgl_adapter_render_diagnostics(
            executor->shared_adapter,
            sv_dashboard_controller_diagnostics(controller));
    }
    if(returned_from_detail) {
        sv_dashboard_controller_request_host_session_return(controller);
    }

    if(render_state->detail_intent.kind ==
       SV_DASHBOARD_DETAIL_INTENT_NONE) {
        executor->has_failed_detail_intent = false;
        executor->detail_intent_failure_reported = false;
    }

    /* A redraw may repeat the same submit intent after admission was refused.
     * Only a new user action, with its own sequence, can submit again. */
    if(render_state->detail_intent.kind == SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION &&
       executor->has_failed_detail_intent &&
       executor->failed_detail_intent_sequence == render_state->detail_intent.sequence) {
        return false;
    }

    bool detail_intent_succeeded = true;
    if(render_state->detail_intent.kind !=
           SV_DASHBOARD_DETAIL_INTENT_NONE &&
       render_state->detail_intent.sequence != 0U &&
       (!executor->has_detail_intent_sequence ||
        executor->last_detail_intent_sequence !=
            render_state->detail_intent.sequence)) {
        detail_intent_succeeded =
            sv_dashboard_controller_execute_detail_intent(
                controller, &render_state->detail_intent);
        if(detail_intent_succeeded) {
            /* Consume an intent only after HostLink admission succeeds. */
            executor->last_detail_intent_sequence =
                render_state->detail_intent.sequence;
            executor->has_detail_intent_sequence = true;
            executor->has_failed_detail_intent = false;
            executor->detail_intent_failure_reported = false;
        } else {
            executor->failed_detail_intent_sequence =
                render_state->detail_intent.sequence;
            executor->has_failed_detail_intent = true;
            executor->detail_intent_failure_reported = false;
        }
    }

    executor->last_render_revision = render_state->revision;
    executor->last_page = page;
    executor->has_render_revision = true;
    return detail_intent_succeeded;
}

void sv_dashboard_ui_executor_tick(sv_dashboard_ui_executor_t *executor,
                                   sv_dashboard_controller_t *controller,
                                   const sv_dashboard_render_state_t *render_state,
                                   uint32_t now_ms)
{
    if(executor == NULL || controller == NULL ||
       executor->shared_adapter == NULL) {
        return;
    }
    if(executor->last_page == LARGE_DASHBOARD_PAGE_DIAGNOSTICS &&
       sv_dashboard_controller_tick_diagnostics(controller, now_ms)) {
        sv_dashboard_lvgl_adapter_render_diagnostics(
            executor->shared_adapter,
            sv_dashboard_controller_diagnostics(controller));
    }
    sv_dashboard_controller_tick(controller, now_ms);
    if(render_state == NULL || !executor->has_render_revision ||
       executor->last_render_revision != render_state->revision) {
        return;
    }
    if(executor->has_motion_frame &&
       (uint32_t)(now_ms - executor->last_motion_frame_ms) <
           SV_DASHBOARD_UI_MOTION_FRAME_MS) {
        return;
    }
    sv_dashboard_lvgl_adapter_tick(executor->shared_adapter, now_ms);
    executor->last_motion_frame_ms = now_ms;
    executor->has_motion_frame = true;
}

void sv_dashboard_ui_executor_stop_animations(
    sv_dashboard_ui_executor_t *executor)
{
    if(executor == NULL || executor->shared_adapter == NULL) return;
    sv_dashboard_lvgl_adapter_stop_animations(executor->shared_adapter);
}

bool sv_dashboard_ui_executor_get_detail_bounds(
    sv_dashboard_ui_executor_t *executor,
    const sv_dashboard_controller_t *controller,
    sv_detail_interaction_bounds_t *bounds)
{
    (void)controller;
    if(executor == NULL || executor->shared_adapter == NULL || bounds == NULL) {
        return false;
    }
    return sv_dashboard_lvgl_adapter_detail_bounds(executor->shared_adapter,
                                                   bounds);
}

bool sv_dashboard_ui_executor_take_detail_history_rebase(
    sv_dashboard_ui_executor_t *executor,
    int32_t *out_delta_y)
{
    if(executor == NULL || executor->shared_adapter == NULL ||
       out_delta_y == NULL) {
        return false;
    }
    return sv_dashboard_lvgl_adapter_take_detail_history_rebase(
        executor->shared_adapter, out_delta_y);
}

bool sv_dashboard_ui_executor_detail_input_blocked(
    const sv_dashboard_ui_executor_t *executor)
{
    return executor != NULL && executor->shared_adapter != NULL &&
           sv_dashboard_lvgl_adapter_detail_input_blocked(
               executor->shared_adapter);
}

bool sv_dashboard_ui_executor_take_detail_intent_failure(
    sv_dashboard_ui_executor_t *executor,
    uint32_t *out_sequence)
{
    if(executor == NULL || out_sequence == NULL ||
       !executor->has_failed_detail_intent ||
       executor->detail_intent_failure_reported ||
       executor->failed_detail_intent_sequence == 0U) {
        return false;
    }
    *out_sequence = executor->failed_detail_intent_sequence;
    /* Keep the retry marker separate from the one-shot diagnostic read.  A
     * caller may retry the same RenderState revision, while production can
     * consume this report exactly once to dispatch the Core rejection action. */
    executor->detail_intent_failure_reported = true;
    return true;
}

int32_t sv_dashboard_ui_executor_list_scroll_y(
    const sv_dashboard_ui_executor_t *executor,
    const sv_dashboard_controller_t *controller)
{
    (void)controller;
    if(executor == NULL || executor->shared_adapter == NULL) return 0;
    return sv_dashboard_lvgl_adapter_list_scroll_y(executor->shared_adapter);
}
