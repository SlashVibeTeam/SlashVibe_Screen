#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sv_sound_feedback_types.h"

typedef struct {
    sv_feedback_cue_t cue;
    uint64_t task_id;
    uint8_t old_state;
    uint8_t new_state;
} sv_feedback_request_t;

enum { SV_FEEDBACK_QUEUE_CAPACITY = 6 };
/* The disappeared items will only be reclaimed after the new snapshot observation is completed. This allows two 32-item catalogs to coexist temporarily. */
enum { SV_FEEDBACK_TRACKED_TASK_CAPACITY = 64 };

typedef struct {
    sv_feedback_request_t queue[SV_FEEDBACK_QUEUE_CAPACITY];
    uint8_t count;
    uint32_t last_navigation_ms;
    uint64_t observed_task_ids[SV_FEEDBACK_TRACKED_TASK_CAPACITY];
    uint8_t observed_task_states[SV_FEEDBACK_TRACKED_TASK_CAPACITY];
    bool observed_task_seen[SV_FEEDBACK_TRACKED_TASK_CAPACITY];
} sv_feedback_service_t;

void sv_feedback_service_init(sv_feedback_service_t *service);
bool sv_feedback_service_request(sv_feedback_service_t *service,
                                 const sv_feedback_request_t *request,
                                 uint32_t now_ms,
                                 const sv_feedback_suppression_t *suppression);
bool sv_feedback_service_take_next(sv_feedback_service_t *service,
                                   sv_feedback_request_t *request);
void sv_feedback_service_begin_snapshot(sv_feedback_service_t *service);
bool sv_feedback_service_observe_task_state(sv_feedback_service_t *service,
                                            uint64_t task_id,
                                            uint8_t state,
                                            uint8_t *old_state);
void sv_feedback_service_finish_snapshot(sv_feedback_service_t *service);
