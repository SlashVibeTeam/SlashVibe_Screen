#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sv_hostlink_fragments.h"
#include "slashvibe_hostlink_snapshot.h"
#include "slashvibe_hostlink_task_state.h"
#include "slashvibe_hostlink_types.h"
#include "slashvibe_task_pool.h"

#ifdef __cplusplus
extern "C" {
#endif

bool sv_task_transaction_reset(uint8_t task_pool_capacity);
bool sv_task_transaction_commit(uint64_t snapshot_sequence);
bool sv_task_transaction_abort(
    uint64_t snapshot_sequence);

slashvibe_hostlink_snapshot_result_t sv_task_transaction_stage(
    const sv_hostlink_message_t *message,
    uint32_t now_ms,
    sv_task_pool_t *task_pool,
    slashvibe_card_state_t *selected_card,
    slashvibe_cards_state_t *cards,
    slashvibe_hostlink_snapshot_parse_result_t *parse_result,
    slashvibe_task_state_result_t *task_result);

#ifdef __cplusplus
}
#endif
