#include "sv_task_transaction.h"

static uint64_t s_pending_sequence;
static uint64_t s_committed_task_sequence;
static sv_task_pool_t s_staged_task_pool;
static bool s_staged_task_pool_initialized;
static sv_task_pool_t *s_pending_task_pool;
static bool s_pending_has_task_pool;

bool sv_task_transaction_reset(uint8_t task_pool_capacity)
{
    s_committed_task_sequence = 0;
    s_pending_sequence = 0;
    s_pending_task_pool = NULL;
    s_pending_has_task_pool = false;
    if(task_pool_capacity == 0U ||
       task_pool_capacity > SLASHVIBE_TASK_POOL_MAX_CAPACITY) {
        if(s_staged_task_pool_initialized) sv_task_pool_reset(&s_staged_task_pool);
        return false;
    }
    if(s_staged_task_pool_initialized &&
       s_staged_task_pool.capacity != task_pool_capacity) {
        sv_task_pool_deinit(&s_staged_task_pool);
        s_staged_task_pool_initialized = false;
    }
    if(!s_staged_task_pool_initialized) {
        s_staged_task_pool_initialized =
            sv_task_pool_init(&s_staged_task_pool, task_pool_capacity);
    } else {
        sv_task_pool_reset(&s_staged_task_pool);
    }
    return s_staged_task_pool_initialized;
}

bool sv_task_transaction_commit(uint64_t snapshot_sequence)
{
    if(snapshot_sequence == 0 || snapshot_sequence != s_pending_sequence) return false;
    if(s_pending_has_task_pool &&
       (s_pending_task_pool == NULL ||
        !sv_task_pool_copy_state(s_pending_task_pool, &s_staged_task_pool))) {
        return false;
    }

    s_committed_task_sequence = s_pending_has_task_pool ? snapshot_sequence : 0;
    s_pending_sequence = 0;
    s_pending_has_task_pool = false;
    s_pending_task_pool = NULL;
    return true;
}

bool sv_task_transaction_abort(uint64_t sequence)
{
    if(sequence == 0 || sequence != s_pending_sequence) return false;
    s_pending_sequence = 0;
    s_pending_has_task_pool = false;
    s_pending_task_pool = NULL;
    return true;
}

static bool stage_task_pool(const sv_task_pool_t *task_pool)
{
    if(task_pool == NULL || task_pool->slots == NULL || task_pool->capacity == 0U) {
        return false;
    }
    if(!s_staged_task_pool_initialized ||
       s_staged_task_pool.capacity != task_pool->capacity) return false;
    return sv_task_pool_copy_state(&s_staged_task_pool, task_pool);
}

slashvibe_hostlink_snapshot_result_t sv_task_transaction_stage(
    const sv_hostlink_message_t *message,
    uint32_t now_ms,
    sv_task_pool_t *task_pool,
    slashvibe_card_state_t *selected_card,
    slashvibe_cards_state_t *cards,
    slashvibe_hostlink_snapshot_parse_result_t *parse_result,
    slashvibe_task_state_result_t *task_result)
{
    s_pending_sequence = 0U;
    s_pending_has_task_pool = false;
    s_pending_task_pool = NULL;
    if(parse_result != NULL) {
        *parse_result = SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_INVALID_ARGUMENT;
    }
    if(task_result != NULL) *task_result = (slashvibe_task_state_result_t){0};
    if(selected_card == NULL || cards == NULL) return SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_HEADER;
    if(message == NULL || message->data == NULL || message->size == 0 || message->sequence == 0)
        return SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_HEADER;
    bool v6 = message->data[0] == 6;
    bool is_task_state = v6 || message->data[0] == SLASHVIBE_TASK_STATE_VERSION;
    bool parsed;
    if(is_task_state) {
        if(v6 && task_result && task_pool && task_pool->has_baseline && !task_pool->stale &&
           !task_pool->connection_baseline_pending && message->sequence == s_committed_task_sequence &&
           message->size >= 26 && slashvibe_hostlink_read_le32(message->data + 14) == task_pool->revision &&
           slashvibe_hostlink_read_le32(message->data + 18) == task_pool->digest) {
            *task_result = (slashvibe_task_state_result_t){.duplicate = true, .revision = task_pool->revision,
                .digest = task_pool->digest, .epoch = task_pool->epoch, .authority = task_pool->authority};
            if(parse_result) *parse_result = SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_OK;
            return SLASHVIBE_HOSTLINK_SNAPSHOT_DUPLICATE_COMPLETE;
        }
        parsed = stage_task_pool(task_pool);
        if(parsed && v6) {
            slashvibe_task_state_result_t local_result;
            parsed = sv_task_state_apply_v6(message->data, message->size, message->sequence, now_ms,
                                            &s_staged_task_pool, task_result ? task_result : &local_result);
        } else if(parsed) {
            parsed = sv_task_state_apply_body(message->data, message->size, message->sequence, now_ms,
                                              &s_staged_task_pool, task_result);
        }
        if(parsed && task_result != NULL && task_result->duplicate && !task_pool->stale &&
           message->sequence == s_committed_task_sequence) {
            if(parse_result) *parse_result = SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_OK;
            return SLASHVIBE_HOSTLINK_SNAPSHOT_DUPLICATE_COMPLETE;
        }
        if(parsed) {
            slashvibe_hostlink_task_state_project(
                &s_staged_task_pool, message->sequence, now_ms, selected_card, cards);
        }
        if(parse_result != NULL) {
            *parse_result = parsed ? SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_OK :
                                     SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_INVALID_BODY;
        }
    } else {
        bool legacy_parsed = slashvibe_hostlink_snapshot_decode_body(
            message->data, message->size, message->sequence, now_ms,
            selected_card, cards);
        slashvibe_hostlink_snapshot_parse_result_t legacy_result =
            legacy_parsed ? SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_OK :
                            SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_INVALID_BODY;
        if(parse_result != NULL) *parse_result = legacy_result;
        parsed = legacy_parsed;
    }
    if(!parsed) {
        return SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_ERROR;
    }
    s_pending_sequence = message->sequence;
    s_pending_task_pool = is_task_state ? task_pool : NULL;
    s_pending_has_task_pool = is_task_state;
    return SLASHVIBE_HOSTLINK_SNAPSHOT_COMPLETE;
}
