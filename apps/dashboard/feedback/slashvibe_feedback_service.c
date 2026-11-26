#include "slashvibe_feedback_service.h"

#include <string.h>

void sv_feedback_service_init(sv_feedback_service_t *service)
{
    if(service != NULL) memset(service, 0, sizeof(*service));
}

bool sv_feedback_service_request(sv_feedback_service_t *service,
                                 const sv_feedback_request_t *request,
                                 uint32_t now_ms,
                                 const sv_feedback_suppression_t *suppression)
{
    if(service == NULL || request == NULL || sv_feedback_suppression_is_active(suppression)) return false;
    if(request->cue == SV_FEEDBACK_NAVIGATE) {
        if((uint32_t)(now_ms - service->last_navigation_ms) < 75U) return false;
        service->last_navigation_ms = now_ms;
        for(uint8_t index = 0; index < service->count; ++index) {
            if(service->queue[index].cue == SV_FEEDBACK_NAVIGATE) {
                service->queue[index] = *request;
                return true;
            }
        }
    }
    if(service->count < SV_FEEDBACK_QUEUE_CAPACITY) {
        service->queue[service->count++] = *request;
        return true;
    }
    uint8_t lowest = 0;
    for(uint8_t index = 1; index < service->count; ++index) {
        if(sv_feedback_cue_priority(service->queue[index].cue) <
           sv_feedback_cue_priority(service->queue[lowest].cue)) lowest = index;
    }
    if(sv_feedback_cue_priority(request->cue) <=
       sv_feedback_cue_priority(service->queue[lowest].cue)) return false;
    service->queue[lowest] = *request;
    return true;
}

bool sv_feedback_service_take_next(sv_feedback_service_t *service,
                                   sv_feedback_request_t *request)
{
    if(service == NULL || request == NULL || service->count == 0) return false;
    uint8_t best = 0;
    for(uint8_t index = 1; index < service->count; ++index) {
        if(sv_feedback_cue_priority(service->queue[index].cue) >
           sv_feedback_cue_priority(service->queue[best].cue)) best = index;
    }
    *request = service->queue[best];
    --service->count;
    if(best != service->count) service->queue[best] = service->queue[service->count];
    return true;
}

void sv_feedback_service_begin_snapshot(sv_feedback_service_t *service)
{
    if(service == NULL) return;
    memset(service->observed_task_seen, 0, sizeof(service->observed_task_seen));
}

bool sv_feedback_service_observe_task_state(sv_feedback_service_t *service,
                                            uint64_t task_id,
                                            uint8_t state,
                                            uint8_t *old_state)
{
    if(service == NULL || task_id == 0) return false;
    uint8_t available = SV_FEEDBACK_TRACKED_TASK_CAPACITY;
    for(uint8_t index = 0; index < SV_FEEDBACK_TRACKED_TASK_CAPACITY; ++index) {
        if(service->observed_task_ids[index] == task_id) {
            bool changed = service->observed_task_states[index] != state;
            if(old_state != NULL) *old_state = service->observed_task_states[index];
            service->observed_task_states[index] = state;
            service->observed_task_seen[index] = true;
            return changed;
        }
        if(service->observed_task_ids[index] == 0 && available == SV_FEEDBACK_TRACKED_TASK_CAPACITY) {
            available = index;
        }
    }
    if(available == SV_FEEDBACK_TRACKED_TASK_CAPACITY) return false;
    service->observed_task_ids[available] = task_id;
    service->observed_task_states[available] = state;
    service->observed_task_seen[available] = true;
    if(old_state != NULL) *old_state = state;
    return false;
}

void sv_feedback_service_finish_snapshot(sv_feedback_service_t *service)
{
    if(service == NULL) return;
    for(uint8_t index = 0; index < SV_FEEDBACK_TRACKED_TASK_CAPACITY; ++index) {
        if(!service->observed_task_seen[index]) {
            service->observed_task_ids[index] = 0;
            service->observed_task_states[index] = 0;
        }
    }
}
