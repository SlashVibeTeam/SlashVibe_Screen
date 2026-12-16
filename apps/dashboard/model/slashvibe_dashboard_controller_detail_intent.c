#include "slashvibe_dashboard_controller.h"

#include "slashvibe_feedback_runtime.h"
#include "slashvibe_hostlink_interaction_action.h"

static void request_send_error_feedback(sv_dashboard_controller_t *controller)
{
    if(controller == NULL) return;
    sv_feedback_request_t request = {.cue = SV_FEEDBACK_ERROR};
    (void)sv_feedback_runtime_request(&controller->feedback,
                                      &request,
                                      lv_tick_get());
}

bool sv_dashboard_controller_execute_detail_intent(
    sv_dashboard_controller_t *controller,
    const sv_dashboard_detail_intent_t *intent)
{
    if(controller == NULL || intent == NULL || intent->sequence == 0U) {
        return false;
    }
    slashvibe_hostlink_interaction_action_t host_action = {
        .task_id = intent->task_id,
        .snapshot_sequence = intent->snapshot_sequence,
        .waiting_id = intent->waiting_id,
        .sequence = intent->sequence,
        .choices = intent->choices,
        .dictation_round = intent->dictation_round,
    };
    switch(intent->kind) {
    case SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION:
        if(intent->option_kind != SV_HOST_WAITING_OPTION_NORMAL &&
           intent->option_kind != SV_HOST_WAITING_OPTION_OTHER &&
           intent->option_kind != SV_HOST_WAITING_OPTION_NAVIGATION_BACK) {
            return false;
        }
        host_action.action = intent->option_kind == SV_HOST_WAITING_OPTION_NAVIGATION_BACK ?
            SLASHVIBE_INTERACTION_ACTION_PREVIOUS_QUESTION : SLASHVIBE_INTERACTION_ACTION_SUBMIT_WAITING_OPTION;
        break;
    case SV_DASHBOARD_DETAIL_INTENT_SKIP_QUESTION:
        host_action.action = SLASHVIBE_INTERACTION_ACTION_SKIP_QUESTION;
        break;
    case SV_DASHBOARD_DETAIL_INTENT_OPEN_HOST_SESSION:
        host_action.action = SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION;
        break;
    case SV_DASHBOARD_DETAIL_INTENT_NONE:
    default:
        return false;
    }
    if(!slashvibe_hostlink_interaction_action_is_enabled(host_action.action)) {
        return false;
    }
    bool sent = slashvibe_hostlink_send_interaction_action(&host_action);
    if(!sent) {
        request_send_error_feedback(controller);
        return false;
    }
    if(host_action.action == SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION) {
        controller->pending_host_session_task_id = host_action.task_id;
        controller->pending_host_session_snapshot_sequence =
            host_action.snapshot_sequence;
        controller->open_sequence = intent->sequence;
        controller->pending_host_session_waiting_id = intent->waiting_id;
        controller->open_started_ms = lv_tick_get();
        controller->host_session_return_pending = true;
    }
    /* Admission only reserves the HostLink pending slot. The handoff success
       animation is driven by the later host-state projection, not enqueue. */
    return true;
}

void sv_dashboard_controller_request_host_session_return(
    sv_dashboard_controller_t *controller)
{
    if(controller == NULL || !controller->host_session_return_pending) return;
    const slashvibe_hostlink_interaction_action_t action = {
        .action = SLASHVIBE_INTERACTION_ACTION_RETURN_HOST_SESSION,
        .sequence = controller->open_sequence,
        .task_id = controller->pending_host_session_task_id,
        .snapshot_sequence = controller->pending_host_session_snapshot_sequence,
    };
    controller->pending_host_session_waiting_id = 0;
    controller->open_sequence = 0;
    controller->host_session_return_pending = false;
    controller->pending_host_session_task_id = 0;
    controller->pending_host_session_snapshot_sequence = 0;
    if(!slashvibe_hostlink_interaction_action_is_enabled(action.action) ||
       !slashvibe_hostlink_send_interaction_action(&action)) {
        slashvibe_hostlink_cancel_open(action.task_id, action.sequence);
        request_send_error_feedback(controller);
    }
}
