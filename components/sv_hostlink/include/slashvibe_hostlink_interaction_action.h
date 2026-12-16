#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "slashvibe_hostlink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SLASHVIBE_HOSTLINK_INTERACTION_ACTION_PAYLOAD_SIZE 35U

typedef enum {
    SLASHVIBE_INTERACTION_ACTION_SUBMIT_WAITING_OPTION = 1,
    SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION = 2,
    SLASHVIBE_INTERACTION_ACTION_RETURN_HOST_SESSION = 3,
    SLASHVIBE_INTERACTION_ACTION_PREVIOUS_QUESTION = 4,
    SLASHVIBE_INTERACTION_ACTION_SKIP_QUESTION = 5,
} slashvibe_interaction_action_kind_t;

typedef struct {
    slashvibe_interaction_action_kind_t action;
    uint32_t sequence;
    uint8_t choices;
    uint32_t dictation_round;
    uint64_t task_id;
    uint64_t snapshot_sequence;
    uint64_t waiting_id;
} slashvibe_hostlink_interaction_action_t;

typedef enum {
    SV_HOST_OPEN_PENDING,
    SV_HOST_OPEN_TAKEN,
    SV_HOST_OPEN_REJECTED,
    SV_HOST_OPEN_UNCONFIRMED,
} sv_host_open_status_t;

size_t slashvibe_hostlink_interaction_action_encode_payload(
    const slashvibe_hostlink_interaction_action_t *action,
    uint8_t *payload,
    size_t capacity);

/* The UI task polls OPEN without waiting for USB. The result remains PENDING
 * until a matching reply arrives. Retain the operation ID after an uncertain
 * write so the UI can use it for RETURN. */
sv_host_open_status_t slashvibe_hostlink_open_status(uint64_t task_id, uint32_t open_sequence);
bool slashvibe_hostlink_host_controls(uint64_t task_id, uint32_t open_sequence);
/* The UI task publishes key ownership on render (KEY2/KEY3 use 0x02/0x04)
 * and clears it on exit. These calls never wait for USB. Each failure can be
 * consumed once. A false result leaves the output untouched. Cancellation
 * affects only the matching operation and cannot recall a write in progress. */
void slashvibe_hostlink_waiting_context(uint64_t task_id, uint64_t waiting_id, uint8_t local_keys);
bool slashvibe_hostlink_recording_active(void);
void slashvibe_hostlink_cancel_open(uint64_t task_id, uint32_t sequence);
void slashvibe_hostlink_cancel_selection(uint32_t sequence);
bool slashvibe_hostlink_take_selection_failure(uint32_t *sequence, bool *missing_round,
                                                bool *unconfirmed);
bool slashvibe_hostlink_interaction_action_transport_admit(
    const uint8_t *payload,
    size_t payload_len);
void slashvibe_hostlink_interaction_action_transport_reset(void);

void slashvibe_hostlink_interaction_action_reset_sequence(void);
void slashvibe_hostlink_interaction_action_set_host_features(uint16_t flags);
void slashvibe_hostlink_interaction_action_set_device_features(uint32_t flags);
bool slashvibe_hostlink_interaction_action_is_enabled(
    slashvibe_interaction_action_kind_t action);
bool slashvibe_hostlink_send_interaction_action(
    const slashvibe_hostlink_interaction_action_t *action);

#ifdef __cplusplus
}
#endif
