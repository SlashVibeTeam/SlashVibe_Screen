#include "sv_hostlink_task_receiver.h"
#include "sv_hostlink_receiver.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "sv_task_transaction.h"
#include "slashvibe_hostlink_state.h"
#include "slashvibe_hostlink_snapshot_commit.h"
#include "slashvibe_hostlink_focus_shift.h"

static const char *TAG = "host_tasks";
static sv_task_pool_t s_task_pool;
static bool s_task_pool_initialized;
static slashvibe_card_state_t *s_rx_selected_card;
static slashvibe_cards_state_t *s_rx_cards;

static bool snapshot_commit_stage_projection(void *opaque)
{
    return slashvibe_hostlink_state_stage_with_timeout(
        s_rx_selected_card, s_rx_cards,
        *(const uint32_t *)opaque);
}

static bool snapshot_commit_confirm(uint64_t snapshot_sequence,
                                    uint32_t now_ms,
                                    void *opaque)
{
    (void)opaque;
    (void)now_ms;
    return sv_task_transaction_commit(snapshot_sequence);
}

static void snapshot_commit_abort(uint64_t snapshot_sequence, void *opaque)
{
    (void)opaque;
    (void)sv_task_transaction_abort(snapshot_sequence);
}

static void snapshot_commit_confirm_projection(void *opaque)
{
    (void)opaque;
    slashvibe_hostlink_state_confirm_staged();
}

static void snapshot_commit_abort_projection(void *opaque)
{
    (void)opaque;
    slashvibe_hostlink_state_abort_staged();
}

static const slashvibe_hostlink_snapshot_commit_ops_t s_snapshot_commit_ops = {
    .stage_projection = snapshot_commit_stage_projection,
    .confirm = snapshot_commit_confirm,
    .abort_pending = snapshot_commit_abort,
    .confirm_projection = snapshot_commit_confirm_projection,
    .abort_projection = snapshot_commit_abort_projection,
};

static void init_task_storage(void)
{
    if(!slashvibe_hostlink_state_init()) {
        ESP_LOGE(TAG, "Failed to allocate HostLink SnapshotStore state");
    }
    if(!s_task_pool_initialized) {
        s_task_pool_initialized = sv_task_pool_init(
            &s_task_pool, SLASHVIBE_TASK_POOL_MAX_CAPACITY);
        if(!s_task_pool_initialized) {
            ESP_LOGE(TAG, "Failed to allocate HostLink task pool");
        }
    }
    if(s_rx_selected_card == NULL) {
        s_rx_selected_card = heap_caps_calloc(
            1U, sizeof(*s_rx_selected_card), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if(s_rx_cards == NULL) {
        s_rx_cards = heap_caps_calloc(
            1U, sizeof(*s_rx_cards), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if(s_rx_selected_card == NULL || s_rx_cards == NULL) {
        ESP_LOGE(TAG, "Failed to allocate HostLink snapshot projection buffers");
    }
}

static bool buffers_ready(void)
{
    return s_rx_selected_card != NULL && s_rx_cards != NULL;
}

static bool pool_ready(void)
{
    return s_task_pool_initialized;
}

static bool stale(void)
{
    return pool_ready() && s_task_pool.stale;
}

static bool reset(void)
{
    if(pool_ready()) sv_task_pool_invalidate_projection_anchor(&s_task_pool);
    return sv_task_transaction_reset(pool_ready() ? s_task_pool.capacity : 0);
}

static void mark_stale(void)
{
    sv_task_pool_mark_stale(&s_task_pool, true);
}

static void begin_connection(void)
{
    sv_task_pool_begin_connection(&s_task_pool);
}

static slashvibe_hostlink_snapshot_result_t publish(
    const sv_hostlink_message_t *message, uint32_t now_ms, uint32_t timeout_ms,
    sv_hostlink_receive_result_t *out)
{
    slashvibe_task_state_result_t task = {0};
    slashvibe_hostlink_snapshot_result_t result = sv_task_transaction_stage(
        message, now_ms, &s_task_pool, s_rx_selected_card, s_rx_cards,
        &out->parse, &task);
    out->ack = (sv_hostlink_task_ack_t){
        .authority = task.authority, .epoch = task.epoch, .revision = task.revision,
        .digest = task.digest, .duplicate = task.duplicate,
        .nack_code = task.nack_code, .nack_detail = task.nack_detail,
    };
    out->committed = result == SLASHVIBE_HOSTLINK_SNAPSHOT_COMPLETE &&
        slashvibe_hostlink_snapshot_commit_execute(&s_snapshot_commit_ops, out->sequence, now_ms, &timeout_ms);
    return result;
}

static slashvibe_hostlink_focus_shift_result_t focus(
    uint64_t current_task_id, int8_t direction, bool absolute, const sv_task_read_state_t *reading,
    uint64_t *out_target_task_id, slashvibe_hostlink_cards_reader_t reader, void *reader_ctx,
    uint32_t timeout_ms)
{
    slashvibe_hostlink_focus_shift_result_t result = SLASHVIBE_HOSTLINK_FOCUS_SHIFT_UNAVAILABLE;
    slashvibe_hostlink_status_t cards_status = SLASHVIBE_HOSTLINK_DISCONNECTED;
    if(s_task_pool_initialized &&
       s_rx_selected_card != NULL && s_rx_cards != NULL &&
       slashvibe_hostlink_get_cards_status_with_timeout(
           s_rx_cards, timeout_ms, &cards_status) &&
       cards_status == SLASHVIBE_HOSTLINK_HAS_CARD &&
       s_rx_cards->mode == SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD) {
        result = absolute ? slashvibe_hostlink_focus_target_locked(
            true, &s_task_pool, current_task_id, reading,
            s_rx_selected_card, s_rx_cards, out_target_task_id,
            timeout_ms) : slashvibe_hostlink_focus_shift_locked(
            true, &s_task_pool, current_task_id, direction,
            s_rx_selected_card, s_rx_cards, out_target_task_id,
            timeout_ms);
    }
    if(result == SLASHVIBE_HOSTLINK_FOCUS_SHIFT_SHIFTED && reader != NULL) {
        reader(SLASHVIBE_HOSTLINK_HAS_CARD, s_rx_cards, reader_ctx);
    }
    return result;
}

enum { TASK_POOL_KIB = (sizeof(sv_task_pool_slot_t) * SLASHVIBE_TASK_POOL_MAX_CAPACITY + 1023U) / 1024U };

static const sv_hostlink_task_store_ops_t s_store = {
    .buffers_ready = buffers_ready,
    .pool_ready = pool_ready,
    .stale = stale,
    .begin_connection = begin_connection,
    .mark_stale = mark_stale,
    .mark_unavailable = slashvibe_hostlink_state_mark_projection_unavailable_with_timeout,
    .ready = slashvibe_hostlink_state_ready_with_timeout,
    .capture = slashvibe_hostlink_get_cards_status_with_timeout,
    .capture_summary = sv_hostlink_tasks_capture_summary,
    .try_read = slashvibe_hostlink_try_read_cards,
    .focus = focus,
};

const sv_hostlink_receiver_t sv_hostlink_task_receiver = {
    .limits = {
        .capacity = SLASHVIBE_TASK_POOL_MAX_CAPACITY,
        .capability_flags = SLASHVIBE_TASK_STATE_CAP_DETAIL_HISTORY | SLASHVIBE_TASK_STATE_CAP_TASK_DETAIL |
                            SLASHVIBE_TASK_STATE_CAP_TOKEN_METRICS | SLASHVIBE_TASK_STATE_CAP_WORKING_ITEMS |
                            SLASHVIBE_TASK_STATE_CAP_EXTENDED_REPLY | SLASHVIBE_TASK_STATE_CAP_LONG_REPLY_4K |
                            SLASHVIBE_TASK_STATE_CAP_IDLE_STATE,
        .history_records = SLASHVIBE_TASK_STATE_DETAIL_HISTORY_MAX_RECORDS,
        .max_operations = SLASHVIBE_TASK_STATE_MAX_WIRE_OPERATIONS,
        .pool_kib = TASK_POOL_KIB > UINT8_MAX ? UINT8_MAX : (uint8_t)TASK_POOL_KIB,
    },
    .init = init_task_storage,
    .reset = reset,
    .channel = &sv_hostlink_snapshot_channel,
    .publish = publish,
    .store = &s_store,
};

#ifdef SLASHVIBE_HOST_TEST
#include "sv_hostlink_receiver_test.h"
void sv_hostlink_tasks_test_bind(const sv_task_pool_t *pool, slashvibe_card_state_t *selected,
                                 slashvibe_cards_state_t *cards)
{
    s_task_pool_initialized = pool != NULL;
    if(pool != NULL) s_task_pool = *pool;
    s_rx_selected_card = selected;
    s_rx_cards = cards;
}

sv_task_pool_t *slashvibe_hostlink_test_focus_shift_pool(void)
{
    return pool_ready() ? &s_task_pool : NULL;
}
#endif
