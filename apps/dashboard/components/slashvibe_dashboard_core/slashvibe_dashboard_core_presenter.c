#include "slashvibe_dashboard_core_presenter.h"

#include <stddef.h>


static sv_dashboard_voice_activity_t voice_activity(
    sv_host_voice_phase_t phase)
{
    switch(phase) {
    case SV_HOST_VOICE_LISTENING:
    case SV_HOST_VOICE_RECORDING:
        return SV_DASHBOARD_VOICE_ACTIVITY_SPEAKING;
    case SV_HOST_VOICE_TRANSCRIBING:
    case SV_HOST_VOICE_SUBMITTING:
    case SV_HOST_VOICE_NONE:
    case SV_HOST_VOICE_FAILED:
    case SV_HOST_VOICE_TRANSCRIPT_READY:
    default:
        return SV_DASHBOARD_VOICE_ACTIVITY_NONE;
    }
}

bool sv_dashboard_core_present(const sv_dashboard_state_t *state,
                               sv_dashboard_render_state_t *render_state)
{
    if(state == NULL || render_state == NULL) return false;
    sv_dashboard_render_state_init(render_state);
    render_state->page = sv_dashboard_core_page_normalize(state->page);
    render_state->token_expanded = false;
    render_state->focus_index = sv_dashboard_state_focus_index(state);
    render_state->detail_index = sv_dashboard_state_detail_index(state);
    render_state->focus_task_id = state->focus_task_id;
    render_state->detail_task_id = state->detail_task_id;
    sv_dashboard_render_state_copy_workspace(
        render_state,
        &state->workspace,
        render_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL ?
            render_state->detail_task_id : 0U);
    uint8_t count = sv_app_workspace_count(&render_state->workspace);
    for(uint8_t i = 0U; i < count; ++i) {
        sv_host_task_t *task = &render_state->workspace.tasks[i];
        /* Reading clears READY notifications. Tasks awaiting an answer or approval remain WAITING.
         * Opening Detail or switching to a collaboration task leaves the request pending. */
        if(state->attention_viewed[i] && task->state == SV_HOST_TASK_CHECK) {
            task->state = SV_HOST_TASK_IDLE;
        }
    }
    render_state->has_tasks =
        sv_app_workspace_has_tasks(&render_state->workspace);
    render_state->global_voice_activity =
        render_state->workspace.voice_overlay.present ? voice_activity(
            render_state->workspace.voice_overlay.phase) :
        SV_DASHBOARD_VOICE_ACTIVITY_NONE;
    /* Voice/transcript data remains in workspace, but V1 presentation is
       global recording feedback only. Detail pages never own Voice state. */
    render_state->detail_interaction = state->detail_interaction;
    render_state->detail_input = state->detail_input;
    render_state->detail_input_sequence = state->detail_input_sequence;
    render_state->detail_rebase_sequence = state->detail_rebase_sequence;
    render_state->detail_input_latch_header =
        state->detail_input_latch_header;
    render_state->detail_scroll_continuous = state->detail_scroll_continuous;
    render_state->detail_intent = state->detail_intent;
    render_state->waiting_transition = state->waiting_transition;
    render_state->scroll_intent = state->scroll_intent;
    render_state->scroll_delta = state->scroll_delta;
    render_state->scroll_intent_sequence = state->scroll_intent_sequence;
    render_state->host_platform = state->host_platform;
    render_state->revision = state->revision;
    if(!render_state->has_tasks) {
        if(render_state->page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
            render_state->page = SV_DASHBOARD_CORE_PAGE_LIST;
        }
        render_state->token_expanded = false;
        render_state->focus_index = UINT8_MAX;
        render_state->detail_index = UINT8_MAX;
        render_state->focus_task_id = 0U;
        render_state->detail_task_id = 0U;
    }
    return true;
}
