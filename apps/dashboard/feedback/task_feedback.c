#include "slashvibe_task_feedback.h"
#include "slashvibe_feedback_runtime.h"

_Static_assert(SV_FEEDBACK_TRACKED_TASK_CAPACITY >= 2U * SLASHVIBE_TASK_CATALOG_CAPACITY,
               "feedback observation must retain two complete catalog generations");

static bool feedback_cue_for_state(sv_host_task_state_t state, sv_feedback_cue_t *cue)
{
    if(cue == NULL) return false;
    switch(state) {
    case SV_HOST_TASK_INPUT:
    case SV_HOST_TASK_APPROVE:
    case SV_HOST_TASK_CHECK:
    case SV_HOST_TASK_ERROR:
        *cue = SV_FEEDBACK_TASK_STATE_CHANGE;
        return true;
    case SV_HOST_TASK_RUN:
    case SV_HOST_TASK_IDLE:
    case SV_HOST_TASK_UNKNOWN:
    default:
        return false;
    }
}

void sv_dashboard_feedback_observe(sv_dashboard_controller_t *controller,
                                       const sv_app_workspace_t *workspace)
{
    if(controller == NULL || workspace == NULL) return;
    sv_feedback_suppression_t suppression;
    sv_feedback_runtime_capture_suppression(&suppression);
    sv_feedback_service_begin_snapshot(&controller->feedback);
    uint8_t count = sv_app_workspace_count(workspace);
    for(uint8_t index = 0; index < count; ++index) {
        const sv_host_task_t *task = sv_app_workspace_task_at(workspace, index);
        if(task != NULL && (task->recording_view ||
                            task->voice_phase == SV_HOST_VOICE_LISTENING ||
                            task->voice_phase == SV_HOST_VOICE_RECORDING)) {
            suppression.ptt_active = true;
        }
    }
    const bool has_catalog = workspace->connection == SV_APP_CONNECTION_READY &&
                             workspace->task_catalog.count > 0U &&
                             workspace->task_catalog.count <= SLASHVIBE_TASK_CATALOG_CAPACITY;
    const uint8_t observed_count = has_catalog ? workspace->task_catalog.count : count;
    for(uint8_t index = 0; index < observed_count; ++index) {
        uint64_t task_id;
        sv_host_task_state_t task_state;
        bool viewed = false;
        if(has_catalog) {
            const sv_task_catalog_entry_t *entry = &workspace->task_catalog.entries[index];
            task_id = entry->task_id;
            task_state = (sv_host_task_state_t)entry->state;
            viewed = entry->read_rank != 0U;
        } else {
            const sv_host_task_t *task = sv_app_workspace_task_at(workspace, index);
            if(task == NULL || !task->has_task) continue;
            task_id = task->task_id;
            task_state = task->state;
        }
        uint8_t old_state = 0;
        if(!sv_feedback_service_observe_task_state(&controller->feedback,
                                                    task_id,
                                                    (uint8_t)task_state,
                                                    &old_state)) {
            continue;
        }
        sv_feedback_cue_t cue;
        if(viewed || old_state != SV_HOST_TASK_RUN ||
           !feedback_cue_for_state(task_state, &cue)) continue;
        sv_feedback_request_t request = {
            .cue = cue,
            .task_id = task_id,
            .old_state = old_state,
            .new_state = (uint8_t)task_state,
        };
        (void)sv_feedback_service_request(&controller->feedback,
                                          &request,
                                          lv_tick_get(),
                                          &suppression);
    }
    sv_feedback_service_finish_snapshot(&controller->feedback);
}
