#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sv_hostlink_receiver.h"
#include "slashvibe_task_pool.h"

/* Caller owns the HostLink snapshot transaction mutex for the whole call. */
slashvibe_hostlink_focus_shift_result_t slashvibe_hostlink_focus_target_locked(
    bool session_ready, sv_task_pool_t *pool, uint64_t target_task_id, const sv_task_read_state_t *reading,
    slashvibe_card_state_t *selected_card, slashvibe_cards_state_t *cards,
    uint64_t *out_target_task_id, uint32_t state_timeout_ms);

slashvibe_hostlink_focus_shift_result_t
slashvibe_hostlink_focus_shift_locked(bool session_ready,
                                      sv_task_pool_t *pool,
                                      uint64_t current_task_id,
                                      int8_t direction,
                                      slashvibe_card_state_t *selected_card,
                                      slashvibe_cards_state_t *cards,
                                      uint64_t *out_target_task_id,
                                      uint32_t state_timeout_ms);
