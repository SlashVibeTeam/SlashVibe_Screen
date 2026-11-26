#include "slashvibe_hostlink_focus_shift.h"

#include "slashvibe_hostlink_state.h"
#include "slashvibe_hostlink_task_state.h"

static slashvibe_hostlink_focus_shift_result_t
focus_locked(bool session_ready,
                                      sv_task_pool_t *pool,
                                      uint64_t current_task_id,
                                      int8_t direction,
                                      bool absolute,
                                      const sv_task_read_state_t *reading,
                                      slashvibe_card_state_t *selected_card,
                                      slashvibe_cards_state_t *cards,
                                      uint64_t *out_target_task_id,
                                      uint32_t state_timeout_ms)
{
    if(out_target_task_id != NULL) *out_target_task_id = 0U;
    bool projection_ready = false;
    if(!session_ready || pool == NULL || selected_card == NULL || cards == NULL ||
       out_target_task_id == NULL ||
       !slashvibe_hostlink_state_projection_ready_with_timeout(
           state_timeout_ms, &projection_ready) || !projection_ready ||
       cards->mode != SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD) {
        return SLASHVIBE_HOSTLINK_FOCUS_SHIFT_UNAVAILABLE;
    }

    sv_task_pool_projection_anchor_t previous_anchor;
    sv_task_pool_capture_projection_anchor(pool, &previous_anchor);
    sv_task_read_state_t previous_reading = pool->reading;
    if(reading != NULL) {
        if(reading->count > SLASHVIBE_TASK_CATALOG_CAPACITY ||
           reading->authority != pool->authority || reading->epoch != pool->epoch) {
            return SLASHVIBE_HOSTLINK_FOCUS_SHIFT_UNAVAILABLE;
        }
        pool->reading = *reading;
    }
    uint64_t snapshot_sequence = cards->snapshot_sequence;
    uint32_t last_update_ms = cards->last_update_ms;
    uint64_t target_task_id = 0U;
    slashvibe_task_state_focus_result_t focus_result =
        absolute ? slashvibe_hostlink_task_state_reproject_target(
            pool, current_task_id, snapshot_sequence, last_update_ms,
            selected_card, cards, &target_task_id) :
        slashvibe_hostlink_task_state_reproject_focus(
            pool, current_task_id, direction,
            snapshot_sequence, last_update_ms,
            selected_card, cards, &target_task_id);
    if(focus_result == SLASHVIBE_TASK_STATE_FOCUS_GLOBAL_BOUNDARY) {
        pool->reading = previous_reading;
        return SLASHVIBE_HOSTLINK_FOCUS_SHIFT_GLOBAL_BOUNDARY;
    }
    if(focus_result != SLASHVIBE_TASK_STATE_FOCUS_SHIFTED) {
        pool->reading = previous_reading;
        return SLASHVIBE_HOSTLINK_FOCUS_SHIFT_UNAVAILABLE;
    }

    if(slashvibe_hostlink_state_stage_with_timeout(
           selected_card, cards, state_timeout_ms)) {
        slashvibe_hostlink_state_confirm_staged();
        *out_target_task_id = target_task_id;
        return SLASHVIBE_HOSTLINK_FOCUS_SHIFT_SHIFTED;
    }

    pool->reading = previous_reading;
    (void)sv_task_pool_restore_projection_anchor(pool, &previous_anchor);
    slashvibe_hostlink_task_state_project(pool, snapshot_sequence, last_update_ms,
                                          selected_card, cards);
    return SLASHVIBE_HOSTLINK_FOCUS_SHIFT_UNAVAILABLE;
}

slashvibe_hostlink_focus_shift_result_t slashvibe_hostlink_focus_shift_locked(
    bool session_ready, sv_task_pool_t *pool, uint64_t current_task_id, int8_t direction,
    slashvibe_card_state_t *selected_card, slashvibe_cards_state_t *cards,
    uint64_t *out_target_task_id, uint32_t state_timeout_ms)
{
    return focus_locked(session_ready, pool, current_task_id, direction, false, NULL,
                        selected_card, cards, out_target_task_id, state_timeout_ms);
}

slashvibe_hostlink_focus_shift_result_t slashvibe_hostlink_focus_target_locked(
    bool session_ready, sv_task_pool_t *pool, uint64_t target_task_id, const sv_task_read_state_t *reading,
    slashvibe_card_state_t *selected_card, slashvibe_cards_state_t *cards,
    uint64_t *out_target_task_id, uint32_t state_timeout_ms)
{
    return focus_locked(session_ready, pool, target_task_id, 0, true, reading,
                        selected_card, cards, out_target_task_id, state_timeout_ms);
}
