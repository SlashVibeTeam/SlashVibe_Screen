#pragma once

#include "slashvibe_hostlink_interaction_action.h"

enum { SV_INTERACTION_CAPACITY = 4 };

typedef struct {
    uint32_t generation;
    uint8_t length;
    uint8_t payload[SLASHVIBE_HOSTLINK_INTERACTION_ACTION_PAYLOAD_SIZE];
} sv_pending_interaction_t;

typedef struct {
    uint64_t task;
    uint32_t sequence;
    uint32_t dictation_round;
    uint8_t kind;
    bool taken;
    bool failed;
    bool unconfirmed;
    bool missing_round;
} sv_interaction_status_t;

/* All accesses are serialized by the HostLink session lock. The UI owns one
 * handoff and one selection at a time. USB writes run outside the lock. */
typedef struct {
    sv_pending_interaction_t items[SV_INTERACTION_CAPACITY];
    unsigned count;
    sv_interaction_status_t open;
    sv_interaction_status_t selection;
} sv_interaction_queue_t;

bool sv_interaction_admit(sv_interaction_queue_t *queue, const uint8_t *payload,
                          size_t length, uint32_t generation);
bool sv_interaction_pop(sv_interaction_queue_t *queue, sv_pending_interaction_t *out);
void sv_interaction_cancel(sv_interaction_queue_t *queue, sv_interaction_status_t *status);
sv_host_open_status_t sv_interaction_open_status(const sv_interaction_queue_t *queue,
                                                uint64_t task, uint32_t sequence);
void sv_interaction_result(sv_interaction_queue_t *queue, const uint8_t *body, size_t size);
void sv_interaction_write_failed(sv_interaction_queue_t *queue, const sv_pending_interaction_t *item);
