#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_hostlink_types.h"
#include "slashvibe_task_pool.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SLASHVIBE_TASK_STATE_VERSION 5U
#define SLASHVIBE_TASK_STATE_AUTHORITY_MAC 1U
#include "slashvibe_hostlink_device_info.h"
#define SLASHVIBE_TASK_STATE_TRANSACTION_HEADER_SIZE 26U
#define SLASHVIBE_TASK_STATE_OPERATION_HEADER_SIZE 6U
#define SLASHVIBE_TASK_STATE_FIELD_MASK_V1 0x7FU
/* Bounded TLV budget: mutations, three extensions per task, four board fields.
 * Extension TLVs attach to existing mutations and do not require new slots. */
#define SLASHVIBE_TASK_STATE_MAX_WIRE_OPERATIONS \
    (SLASHVIBE_TASK_POOL_MAX_OPERATIONS + 3U * SLASHVIBE_TASK_POOL_MAX_CAPACITY + 4U)

typedef struct {
    sv_task_pool_apply_status_t apply_status;
    uint8_t nack_code;
    uint32_t nack_detail;
    uint8_t authority;
    uint32_t epoch;
    uint32_t revision;
    uint32_t digest;
    bool duplicate;
} slashvibe_task_state_result_t;

bool slashvibe_hostlink_task_state_apply(const uint8_t *payload,
                                         uint32_t payload_len,
                                         uint64_t frame_sequence,
                                         uint32_t now_ms,
                                         sv_task_pool_t *pool,
                                         slashvibe_task_state_result_t *out_result);
/* For messages already checked by the fragment channel. */
bool sv_task_parse_token_metrics(const uint8_t *body, uint16_t length, uint16_t *flags,
                                 slashvibe_token_metric_t *metrics, uint8_t *count, uint8_t *selected);
bool sv_task_state_apply_v6(const uint8_t *data, size_t size, uint64_t sequence, uint32_t now,
                            sv_task_pool_t *pool, slashvibe_task_state_result_t *result);

bool sv_task_state_apply_body(const uint8_t *payload,
                                         uint32_t payload_len,
                                         uint64_t frame_sequence,
                                         uint32_t now_ms,
                                         sv_task_pool_t *pool,
                                         slashvibe_task_state_result_t *out_result);

void slashvibe_hostlink_task_state_project(const sv_task_pool_t *pool,
                                           uint64_t snapshot_sequence,
                                           uint32_t now_ms,
                                           slashvibe_card_state_t *selected_card,
                                           slashvibe_cards_state_t *cards);
typedef enum {
    SLASHVIBE_TASK_STATE_FOCUS_UNAVAILABLE = 0,
    SLASHVIBE_TASK_STATE_FOCUS_SHIFTED,
    SLASHVIBE_TASK_STATE_FOCUS_GLOBAL_BOUNDARY,
} slashvibe_task_state_focus_result_t;
slashvibe_task_state_focus_result_t slashvibe_hostlink_task_state_reproject_target(
    sv_task_pool_t *pool, uint64_t task_id, uint64_t snapshot_sequence, uint32_t now_ms,
    slashvibe_card_state_t *selected_card, slashvibe_cards_state_t *cards,
    uint64_t *out_target_task_id);

slashvibe_task_state_focus_result_t
slashvibe_hostlink_task_state_reproject_focus(
    sv_task_pool_t *pool,
    uint64_t current_task_id,
    int8_t direction,
    uint64_t snapshot_sequence,
    uint32_t now_ms,
    slashvibe_card_state_t *selected_card,
    slashvibe_cards_state_t *cards,
    uint64_t *out_target_task_id);

#ifdef __cplusplus
}
#endif
