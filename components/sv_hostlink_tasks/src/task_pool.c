#include "slashvibe_task_pool.h"
#include "slashvibe_task_attention.h"

#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

typedef struct {
    uint64_t ids[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    const sv_host_task_t *tasks[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    uint32_t task_revisions[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    uint8_t slots[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    uint8_t count;
    uint64_t order[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    uint64_t selected_task_id;
    uint64_t focused_task_id;
    uint64_t projection_start_task_id;
    bool projection_anchor_active;
    uint8_t projection_anchor_authority;
    uint32_t projection_anchor_epoch;
    sv_task_pool_board_meta_t board_meta;
    uint16_t token_flags;
    slashvibe_token_metric_t token_metrics[SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS];
    uint8_t token_metric_count;
    uint8_t token_selected_index;
    bool has_token_metrics;
} sv_task_pool_prepared_t;

static void *task_pool_calloc(size_t count, size_t size)
{
#ifdef ESP_PLATFORM
    return heap_caps_calloc(count, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return calloc(count, size);
#endif
}

static void task_pool_free(void *memory)
{
#ifdef ESP_PLATFORM
    heap_caps_free(memory);
#else
    free(memory);
#endif
}

static uint32_t capacity_mask(uint8_t capacity)
{
    return capacity == 32U ? UINT32_MAX : ((1U << capacity) - 1U);
}

static size_t index_bucket(uint64_t task_id)
{
    uint64_t mixed = task_id ^ (task_id >> 33U);
    mixed *= UINT64_C(0xff51afd7ed558ccd);
    mixed ^= mixed >> 33U;
    return (size_t)mixed & (SLASHVIBE_TASK_POOL_INDEX_CAPACITY - 1U);
}

static void rebuild_index(sv_task_pool_t *pool)
{
    memset(pool->index_keys, 0, sizeof(pool->index_keys));
    memset(pool->index_slots, 0xFF, sizeof(pool->index_slots));
    for(uint8_t slot = 0; slot < pool->capacity; ++slot) {
        if(!pool->slots[slot].occupied) continue;
        uint64_t task_id = pool->slots[slot].task.task_id;
        size_t bucket = index_bucket(task_id);
        for(size_t probe = 0; probe < SLASHVIBE_TASK_POOL_INDEX_CAPACITY; ++probe) {
            size_t index = (bucket + probe) & (SLASHVIBE_TASK_POOL_INDEX_CAPACITY - 1U);
            if(pool->index_keys[index] == 0) {
                pool->index_keys[index] = task_id;
                pool->index_slots[index] = slot;
                break;
            }
        }
    }
}

static int16_t slot_for_id(const sv_task_pool_t *pool, uint64_t task_id)
{
    if(pool == NULL || pool->slots == NULL || task_id == 0) return -1;
    size_t bucket = index_bucket(task_id);
    for(size_t probe = 0; probe < SLASHVIBE_TASK_POOL_INDEX_CAPACITY; ++probe) {
        size_t index = (bucket + probe) & (SLASHVIBE_TASK_POOL_INDEX_CAPACITY - 1U);
        if(pool->index_keys[index] == task_id) return pool->index_slots[index];
        if(pool->index_keys[index] == 0) return -1;
    }
    return -1;
}

static int16_t prepared_index(const sv_task_pool_prepared_t *prepared, uint64_t task_id)
{
    for(uint8_t i = 0; i < prepared->count; ++i) {
        if(prepared->ids[i] == task_id) return i;
    }
    return -1;
}

static const sv_task_pool_operation_t *operation_for_id(
    const sv_task_pool_transaction_t *transaction,
    uint64_t task_id)
{
    for(uint16_t i = 0; i < transaction->operation_count; ++i) {
        if(transaction->operations[i].task_id == task_id) {
            return &transaction->operations[i];
        }
    }
    return NULL;
}

static bool operation_ids_are_unique(const sv_task_pool_transaction_t *transaction)
{
    for(uint16_t i = 0; i < transaction->operation_count; ++i) {
        uint64_t task_id = transaction->operations[i].task_id;
        if(task_id == 0) return false;
        for(uint16_t prior = 0; prior < i; ++prior) {
            if(transaction->operations[prior].task_id == task_id) return false;
        }
    }
    return true;
}

static sv_task_pool_apply_status_t validate_transaction_header(
    const sv_task_pool_t *pool,
    const sv_task_pool_transaction_t *transaction)
{
    if(pool == NULL || pool->slots == NULL || transaction == NULL ||
       transaction->authority == 0 || transaction->epoch == 0 ||
       transaction->global_revision == 0 ||
       transaction->operation_count > SLASHVIBE_TASK_POOL_MAX_OPERATIONS ||
       (transaction->operation_count > 0 && transaction->operations == NULL)) {
        return SV_TASK_POOL_APPLY_INVALID_ARGUMENT;
    }

    if(pool->has_baseline && transaction->epoch == pool->epoch &&
       transaction->global_revision == pool->revision) {
        if(transaction->result_digest != pool->digest || transaction->authority != pool->authority) {
            return SV_TASK_POOL_APPLY_REVISION_CONFLICT;
        }
        if(!pool->stale) return SV_TASK_POOL_APPLY_DUPLICATE;
        if(transaction->kind != SV_TASK_POOL_TXN_FULL) return SV_TASK_POOL_APPLY_NO_BASELINE;
    }

    if(transaction->kind == SV_TASK_POOL_TXN_FULL) {
        if(transaction->base_revision != 0 || !transaction->has_order ||
           !transaction->has_selection) {
            return SV_TASK_POOL_APPLY_INVALID_ARGUMENT;
        }
        if(pool->has_baseline && transaction->epoch == pool->epoch &&
           transaction->global_revision < pool->revision) {
            return SV_TASK_POOL_APPLY_REVISION_GAP;
        }
        return SV_TASK_POOL_APPLY_OK;
    }

    if(transaction->kind != SV_TASK_POOL_TXN_DELTA) {
        return SV_TASK_POOL_APPLY_INVALID_ARGUMENT;
    }
    if(!pool->has_baseline || pool->stale) return SV_TASK_POOL_APPLY_NO_BASELINE;
    if(transaction->epoch != pool->epoch || transaction->authority != pool->authority) {
        return SV_TASK_POOL_APPLY_EPOCH_MISMATCH;
    }
    if(transaction->base_revision != pool->revision ||
       transaction->global_revision <= transaction->base_revision) {
        return SV_TASK_POOL_APPLY_REVISION_GAP;
    }
    return SV_TASK_POOL_APPLY_OK;
}

static sv_task_pool_apply_status_t prepare_membership(
    const sv_task_pool_t *pool,
    const sv_task_pool_transaction_t *transaction,
    sv_task_pool_prepared_t *prepared)
{
    memset(prepared, 0, sizeof(*prepared));
    if(!operation_ids_are_unique(transaction)) return SV_TASK_POOL_APPLY_INVALID_OPERATION;

    if(transaction->kind == SV_TASK_POOL_TXN_DELTA) {
        for(uint8_t i = 0; i < pool->count; ++i) {
            uint64_t task_id = pool->order[i];
            const sv_task_pool_operation_t *operation = operation_for_id(transaction, task_id);
            if(operation != NULL && operation->kind == SV_TASK_POOL_OP_REMOVE) continue;
            int16_t slot = slot_for_id(pool, task_id);
            if(slot < 0) return SV_TASK_POOL_APPLY_INVALID_OPERATION;
            prepared->ids[prepared->count] = task_id;
            prepared->tasks[prepared->count] = &pool->slots[slot].task;
            prepared->task_revisions[prepared->count] = pool->slots[slot].task_revision;
            prepared->count++;
        }
    }

    for(uint16_t i = 0; i < transaction->operation_count; ++i) {
        const sv_task_pool_operation_t *operation = &transaction->operations[i];
        if(operation->task_revision == 0) return SV_TASK_POOL_APPLY_INVALID_OPERATION;
        if(operation->kind == SV_TASK_POOL_OP_REMOVE) {
            if(transaction->kind == SV_TASK_POOL_TXN_FULL) {
                return SV_TASK_POOL_APPLY_INVALID_OPERATION;
            }
            continue;
        }
        if(operation->kind != SV_TASK_POOL_OP_UPSERT || !operation->task.has_task ||
           operation->task.task_id == 0 || operation->task.task_id != operation->task_id) {
            return SV_TASK_POOL_APPLY_INVALID_OPERATION;
        }

        int16_t current_slot = slot_for_id(pool, operation->task_id);
        bool same_authority_epoch = pool->has_baseline &&
                                    transaction->authority == pool->authority &&
                                    transaction->epoch == pool->epoch;
        if(current_slot >= 0 && same_authority_epoch &&
           operation->task_revision < pool->slots[current_slot].task_revision) {
            return SV_TASK_POOL_APPLY_INVALID_OPERATION;
        }

        int16_t index = prepared_index(prepared, operation->task_id);
        if(index < 0) {
            if(prepared->count >= pool->capacity) {
                return SV_TASK_POOL_APPLY_CAPACITY_EXCEEDED;
            }
            index = prepared->count++;
            prepared->ids[index] = operation->task_id;
        }
        prepared->tasks[index] = &operation->task;
        prepared->task_revisions[index] = operation->task_revision;
    }

    if(prepared->count != transaction->result_task_count) {
        return prepared->count > pool->capacity ?
               SV_TASK_POOL_APPLY_CAPACITY_EXCEEDED : SV_TASK_POOL_APPLY_INVALID_OPERATION;
    }
    return SV_TASK_POOL_APPLY_OK;
}

static sv_task_pool_apply_status_t prepare_order_and_selection(
    const sv_task_pool_t *pool,
    const sv_task_pool_transaction_t *transaction,
    sv_task_pool_prepared_t *prepared)
{
    if(transaction->has_order) {
        if(transaction->order_count != prepared->count ||
           (transaction->order_count > 0 && transaction->order == NULL)) {
            return SV_TASK_POOL_APPLY_INVALID_ORDER;
        }
        for(uint8_t i = 0; i < prepared->count; ++i) {
            uint64_t task_id = transaction->order[i];
            if(task_id == 0 || prepared_index(prepared, task_id) < 0) {
                return SV_TASK_POOL_APPLY_INVALID_ORDER;
            }
            for(uint8_t prior = 0; prior < i; ++prior) {
                if(transaction->order[prior] == task_id) return SV_TASK_POOL_APPLY_INVALID_ORDER;
            }
            prepared->order[i] = task_id;
        }
    } else {
        for(uint8_t i = 0; i < prepared->count; ++i) prepared->order[i] = prepared->ids[i];
    }

    prepared->selected_task_id = transaction->has_selection ?
                                 transaction->selected_task_id : pool->selected_task_id;
    if(prepared->selected_task_id != 0 &&
       prepared_index(prepared, prepared->selected_task_id) < 0) {
        return SV_TASK_POOL_APPLY_INVALID_SELECTION;
    }
    prepared->board_meta = transaction->has_board_meta ?
                           transaction->board_meta : pool->board_meta;
    if(transaction->has_token_metrics) {
        if(transaction->token_metric_count > SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS ||
           (transaction->token_metric_count > 0U && transaction->token_metrics == NULL) ||
           (transaction->token_selected_index != 0xFFU &&
            transaction->token_selected_index >= transaction->token_metric_count)) {
            return SV_TASK_POOL_APPLY_INVALID_OPERATION;
        }
        prepared->token_flags = transaction->token_flags;
        prepared->token_metric_count = transaction->token_metric_count;
        prepared->token_selected_index = transaction->token_selected_index;
        prepared->has_token_metrics = true;
        if(transaction->token_metric_count > 0U) {
            memcpy(prepared->token_metrics,
                   transaction->token_metrics,
                   transaction->token_metric_count * sizeof(*transaction->token_metrics));
        }
    } else if(transaction->kind == SV_TASK_POOL_TXN_DELTA && pool->has_token_metrics) {
        prepared->token_flags = pool->token_flags;
        prepared->token_metric_count = pool->token_metric_count;
        prepared->token_selected_index = pool->token_selected_index;
        prepared->has_token_metrics = true;
        memcpy(prepared->token_metrics,
               pool->token_metrics,
               pool->token_metric_count * sizeof(*pool->token_metrics));
    }
    return SV_TASK_POOL_APPLY_OK;
}

static void digest_byte(uint32_t *crc, uint8_t value)
{
    *crc ^= value;
    for(uint8_t bit = 0; bit < 8U; ++bit) {
        *crc = (*crc & 1U) ? ((*crc >> 1U) ^ 0xEDB88320U) : (*crc >> 1U);
    }
}

static void digest_le16(uint32_t *crc, uint16_t value)
{
    digest_byte(crc, (uint8_t)value);
    digest_byte(crc, (uint8_t)(value >> 8U));
}

static void digest_le32(uint32_t *crc, uint32_t value)
{
    for(uint8_t i = 0; i < 4U; ++i) digest_byte(crc, (uint8_t)(value >> (i * 8U)));
}

static void digest_le64(uint32_t *crc, uint64_t value)
{
    for(uint8_t i = 0; i < 8U; ++i) digest_byte(crc, (uint8_t)(value >> (i * 8U)));
}

static uint16_t bounded_text_length(const char *text, size_t capacity)
{
    size_t length = 0;
    while(length < capacity && text[length] != '\0') length++;
    return (uint16_t)length;
}

static void digest_text_bytes(uint32_t *crc, const char *text, uint16_t length)
{
    for(uint16_t i = 0; i < length; ++i) digest_byte(crc, (uint8_t)text[i]);
}

static void digest_token_metrics(uint32_t *crc,
                                 const sv_task_pool_prepared_t *prepared)
{
    digest_le16(crc, prepared->token_flags);
    digest_byte(crc, prepared->token_metric_count);
    digest_byte(crc, prepared->token_selected_index);
    for(uint8_t i = 0; i < prepared->token_metric_count; ++i) {
        const slashvibe_token_metric_t *metric = &prepared->token_metrics[i];
        uint16_t name_len = bounded_text_length(metric->name, sizeof(metric->name));
        uint16_t unit_len = bounded_text_length(metric->unit, sizeof(metric->unit));
        uint16_t source_len = bounded_text_length(metric->source, sizeof(metric->source));
        digest_byte(crc, 1U);
        digest_byte(crc, (uint8_t)(78U + name_len + unit_len + source_len));
        digest_le64(crc, metric->token_id);
        digest_byte(crc, (uint8_t)metric->provider);
        digest_byte(crc, (uint8_t)metric->billing_kind);
        digest_byte(crc, (uint8_t)metric->health);
        digest_byte(crc, metric->flags);
        digest_le64(crc, metric->updated_at_ms);
        digest_le64(crc, (uint64_t)metric->collapsed_milli);
        digest_le64(crc, (uint64_t)metric->primary_milli);
        digest_le64(crc, (uint64_t)metric->secondary_milli);
        digest_le64(crc, (uint64_t)metric->daily_limit_milli);
        digest_le64(crc, (uint64_t)metric->monthly_limit_milli);
        digest_le64(crc, metric->reset_at_ms);
        digest_le32(crc, metric->window_seconds);
        digest_byte(crc, (uint8_t)name_len);
        digest_byte(crc, (uint8_t)unit_len);
        digest_byte(crc, (uint8_t)source_len);
        digest_byte(crc, 0U);
        digest_text_bytes(crc, metric->name, name_len);
        digest_text_bytes(crc, metric->unit, unit_len);
        digest_text_bytes(crc, metric->source, source_len);
    }
}

static void digest_field(uint32_t *crc, uint8_t id, uint16_t length)
{
    digest_byte(crc, id);
    digest_le16(crc, length);
}

static uint16_t waiting_wire_size(const sv_host_waiting_t *w)
{
    if(!w->question_type) return 0;
    size_t size = 13 + strlen(w->question);
    for(unsigned i = 0; i < w->option_count; ++i)
        size += 11 + strlen(w->options[i].label);
    if(w->draft.choices) size += 5 + strlen(w->draft.text);
    return (uint16_t)size;
}

static void digest_waiting(uint32_t *crc, const sv_host_waiting_t *w, uint16_t length)
{
    digest_field(crc, 8, length);
    digest_le64(crc, w->waiting_id);
    digest_byte(crc, w->question_type);
    digest_byte(crc, w->right_action | (w->can_go_back ? 0x80 : 0));
    uint16_t size = (uint16_t)strlen(w->question);
    digest_le16(crc, size);
    digest_text_bytes(crc, w->question, size);
    digest_byte(crc, w->option_count);
    for(unsigned i = 0; i < w->option_count; ++i) {
        const sv_host_waiting_option_t *option = &w->options[i];
        digest_le64(crc, option->option_id);
        digest_byte(crc, option->kind == SV_HOST_WAITING_OPTION_OTHER);
        size = (uint16_t)strlen(option->label);
        digest_le16(crc, size);
        digest_text_bytes(crc, option->label, size);
    }
    if(w->draft.choices) {
        digest_byte(crc, w->draft.choices);
        digest_le32(crc, w->draft.dictation_round);
        digest_text_bytes(crc, w->draft.text, strlen(w->draft.text));
    }
    if (w->question_total > 0) {
        digest_field(crc, 9, 6);
        digest_byte(crc, 1);
        digest_byte(crc, (w->can_skip ? 1U : 0U) |
                         (w->can_open_host_session ? 2U : 0U) |
                         (w->completing_on_mac ? 4U : 0U));
        digest_le16(crc, w->question_index);
        digest_le16(crc, w->question_total);
    }
}

static void digest_full_record(uint32_t *crc, const sv_host_task_t *task, uint32_t revision)
{
    const char *text[] = {task->title, task->progress_text, task->prompt_text, task->reply_text};
    uint16_t sizes[4];
    uint16_t waiting = waiting_wire_size(&task->waiting);
    uint32_t length = 12 + 7 * 3 + 6; /* identity, TLV headers, numeric fields */
    for(unsigned i = 0; i < 4; ++i) {
        sizes[i] = (uint16_t)strlen(text[i]);
        length += sizes[i];
    }
    if(waiting) length += 3 + waiting;
    if (waiting && task->waiting.question_total > 0) {
        length += 3 + 6;
    }
    digest_byte(crc, 1);
    digest_le32(crc, length);
    digest_le64(crc, task->task_id);
    digest_le32(crc, revision);
    digest_field(crc, 1, 1);
    digest_byte(crc, task->provider);
    digest_field(crc, 2, 1);
    digest_byte(crc, task->state);
    digest_field(crc, 3, 4);
    digest_le32(crc, task->elapsed_seconds);
    for(unsigned i = 0; i < 4; ++i) {
        digest_field(crc, (uint8_t)(4 + i), sizes[i]);
        digest_text_bytes(crc, text[i], sizes[i]);
    }
    if(waiting) digest_waiting(crc, &task->waiting, waiting);
}

static uint32_t prepared_digest(const sv_task_pool_prepared_t *prepared, bool field_delta_format)
{
    uint8_t sorted[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    for(uint8_t i = 0; i < prepared->count; ++i) sorted[i] = i;
    for(uint8_t i = 1; i < prepared->count; ++i) {
        uint8_t value = sorted[i];
        uint8_t position = i;
        while(position > 0 && prepared->ids[sorted[position - 1U]] > prepared->ids[value]) {
            sorted[position] = sorted[position - 1U];
            position--;
        }
        sorted[position] = value;
    }

    uint32_t crc = 0xFFFFFFFFU;
    if(field_delta_format) {
        for(unsigned i = 0; i < prepared->count; ++i) {
            uint8_t index = sorted[i];
            digest_full_record(&crc, prepared->tasks[index], prepared->task_revisions[index]);
        }
        digest_byte(&crc, 4);
        digest_le32(&crc, prepared->count * 8U);
        for(unsigned i = 0; i < prepared->count; ++i) digest_le64(&crc, prepared->order[i]);
        digest_byte(&crc, 5);
        digest_le32(&crc, 8);
        digest_le64(&crc, prepared->selected_task_id);
        if(prepared->has_token_metrics && (prepared->token_metric_count || prepared->token_flags)) {
            uint32_t size = 4;
            for(unsigned i = 0; i < prepared->token_metric_count; ++i) {
                const slashvibe_token_metric_t *m = &prepared->token_metrics[i];
                size += 78 + strlen(m->name) + strlen(m->unit) + strlen(m->source);
            }
            digest_byte(&crc, 6);
            digest_le32(&crc, size);
            digest_token_metrics(&crc, prepared);
        }
        if(prepared->board_meta.board_flags || prepared->board_meta.hidden_count) {
            digest_byte(&crc, 7);
            digest_le32(&crc, 4);
            digest_le16(&crc, prepared->board_meta.board_flags);
            digest_le16(&crc, prepared->board_meta.hidden_count);
        }
        return ~crc;
    }
    digest_le16(&crc, prepared->count);
    for(uint8_t sorted_index = 0; sorted_index < prepared->count; ++sorted_index) {
        uint8_t index = sorted[sorted_index];
        const sv_host_task_t *task = prepared->tasks[index];
        digest_le64(&crc, prepared->ids[index]);
        digest_le32(&crc, prepared->task_revisions[index]);
        digest_le32(&crc, 0x7FU);
        digest_byte(&crc, (uint8_t)task->provider);
        digest_byte(&crc, (uint8_t)task->state);
        digest_le16(&crc, 0U);
        digest_le32(&crc, task->elapsed_seconds);
        uint16_t title_length = bounded_text_length(task->title, sizeof(task->title));
        uint16_t progress_length = bounded_text_length(task->progress_text,
                                                       sizeof(task->progress_text));
        uint16_t prompt_length = bounded_text_length(task->prompt_text,
                                                     sizeof(task->prompt_text));
        uint16_t reply_length = bounded_text_length(task->reply_text,
                                                    sizeof(task->reply_text));
        digest_le16(&crc, title_length);
        digest_le16(&crc, progress_length);
        digest_le16(&crc, prompt_length);
        digest_le16(&crc, reply_length);
        digest_text_bytes(&crc, task->title, title_length);
        digest_text_bytes(&crc, task->progress_text, progress_length);
        digest_text_bytes(&crc, task->prompt_text, prompt_length);
        digest_text_bytes(&crc, task->reply_text, reply_length);
    }
    digest_le16(&crc, prepared->count);
    digest_le16(&crc, 0U);
    for(uint8_t i = 0; i < prepared->count; ++i) digest_le64(&crc, prepared->order[i]);
    digest_le64(&crc, prepared->selected_task_id);
    digest_le16(&crc, prepared->board_meta.board_flags);
    digest_le16(&crc, prepared->board_meta.hidden_count);
    digest_le16(&crc, prepared->board_meta.token_flags);
    digest_le16(&crc, prepared->board_meta.token_metric_count);
    if(prepared->has_token_metrics) digest_token_metrics(&crc, prepared);
    return crc ^ 0xFFFFFFFFU;
}

static void prepare_slot_assignment(const sv_task_pool_t *pool,
                                    sv_task_pool_prepared_t *prepared)
{
    uint32_t available = capacity_mask(pool->capacity);
    for(uint8_t i = 0; i < prepared->count; ++i) {
        int16_t slot = slot_for_id(pool, prepared->ids[i]);
        if(slot >= 0) {
            prepared->slots[i] = (uint8_t)slot;
            available &= ~(1U << slot);
        } else {
            prepared->slots[i] = 0xFF;
        }
    }
    for(uint8_t i = 0; i < prepared->count; ++i) {
        if(prepared->slots[i] != 0xFF) continue;
        for(uint8_t slot = 0; slot < pool->capacity; ++slot) {
            if((available & (1U << slot)) != 0) {
                prepared->slots[i] = slot;
                available &= ~(1U << slot);
                break;
            }
        }
    }
}

static void choose_projection_anchor(const sv_task_pool_t *pool,
                                     const sv_task_pool_transaction_t *transaction,
                                     sv_task_pool_prepared_t *prepared)
{
    bool same_epoch = pool->projection_anchor_active && pool->has_baseline &&
                      pool->projection_anchor_authority == transaction->authority &&
                      pool->projection_anchor_epoch == transaction->epoch;
    bool anchor_survives = same_epoch && pool->focused_task_id != 0U &&
                           prepared_index(prepared, pool->focused_task_id) >= 0;
    prepared->projection_anchor_active = anchor_survives;
    if(anchor_survives) {
        prepared->focused_task_id = pool->focused_task_id;
        prepared->projection_start_task_id = pool->projection_start_task_id;
        prepared->projection_anchor_authority = transaction->authority;
        prepared->projection_anchor_epoch = transaction->epoch;
        return;
    }

    prepared->focused_task_id = prepared->selected_task_id;
    if(prepared->focused_task_id == 0U && prepared->count > 0U) {
        prepared->focused_task_id = prepared->order[0];
    }
}

static void commit_prepared(sv_task_pool_t *pool,
                            const sv_task_pool_transaction_t *transaction,
                            sv_task_pool_prepared_t *prepared)
{
    bool connection_baseline = !pool->has_baseline || pool->connection_baseline_pending;
    /* Transaction epochs can change during failure repair without a connection change. */
    pool->reading.authority = transaction->authority;
    pool->reading.epoch = transaction->epoch;
    bool used[SLASHVIBE_TASK_POOL_MAX_CAPACITY] = {false};
    for(uint8_t i = 0; i < prepared->count; ++i) used[prepared->slots[i]] = true;

    for(uint8_t slot = 0; slot < pool->capacity; ++slot) {
        if(pool->slots[slot].occupied && !used[slot]) {
            pool->slots[slot].occupied = false;
            pool->slots[slot].task_revision = 0;
            memset(&pool->slots[slot].task, 0, sizeof(pool->slots[slot].task));
            memset(&pool->slots[slot].working_history, 0,
                   sizeof(pool->slots[slot].working_history));
            memset(&pool->slots[slot].working_items, 0,
                   sizeof(pool->slots[slot].working_items));
            pool->slots[slot].generation++;
            if(pool->slots[slot].generation == 0) pool->slots[slot].generation = 1;
        }
    }

    for(uint8_t i = 0; i < prepared->count; ++i) {
        sv_task_pool_slot_t *slot = &pool->slots[prepared->slots[i]];
        if(!slot->occupied || slot->task.task_id != prepared->tasks[i]->task_id ||
           connection_baseline ||
           !sv_host_task_attention_content_equal(&slot->task, prepared->tasks[i])) {
            ++pool->attention_sequence;
            if(pool->attention_sequence == 0U) ++pool->attention_sequence;
            slot->attention_version = pool->attention_sequence;
        }
        const slashvibe_working_history_t *history =
            prepared->tasks[i]->prompt_history != NULL ?
            prepared->tasks[i]->prompt_history :
            prepared->tasks[i]->working_history;
        const slashvibe_working_items_t *working_items =
            prepared->tasks[i]->working_items;
        if(!slot->occupied) {
            if(slot->generation == 0) slot->generation = 1;
            slot->occupied = true;
        }
        slot->task = *prepared->tasks[i];
        if(history != NULL) slot->working_history = *history;
        else memset(&slot->working_history, 0, sizeof(slot->working_history));
        slot->task.working_history = &slot->working_history;
        if(working_items != NULL) slot->working_items = *working_items;
        else memset(&slot->working_items, 0, sizeof(slot->working_items));
        slot->task.prompt_history = slot->task.semantic_detail_lists ?
            &slot->working_history : NULL;
        slot->task.working_items = slot->task.semantic_detail_lists ?
            &slot->working_items : NULL;
        slot->task_revision = prepared->task_revisions[i];
    }

    pool->count = prepared->count;
    if(connection_baseline) {
        /* Mac distinguishes historical IDLE from newly completed CHECK. Never
         * dismiss CHECK merely because it arrived in the first FULL. */
        memset(&pool->reading, 0, sizeof(pool->reading));
        pool->reading.authority = transaction->authority;
        pool->reading.epoch = transaction->epoch;
        pool->reading.count = prepared->count;
        for(uint8_t i = 0U; i < prepared->count; ++i) {
            int index = prepared_index(prepared, prepared->order[i]);
            const sv_task_pool_slot_t *slot = &pool->slots[prepared->slots[index]];
            pool->reading.records[i] = (sv_dashboard_attention_record_t){
                .task_id = slot->task.task_id,
                .attention_version = slot->attention_version,
                .read_rank = slot->task.state == SV_HOST_TASK_IDLE ? i + 1U : 0U,
            };
        }
    }
    memcpy(pool->order, prepared->order, sizeof(pool->order));
    pool->selected_task_id = prepared->selected_task_id;
    pool->focused_task_id = prepared->focused_task_id;
    pool->projection_start_task_id = prepared->projection_start_task_id;
    pool->projection_anchor_active = prepared->projection_anchor_active;
    pool->projection_anchor_authority = prepared->projection_anchor_authority;
    pool->projection_anchor_epoch = prepared->projection_anchor_epoch;
    pool->authority = transaction->authority;
    pool->epoch = transaction->epoch;
    pool->revision = transaction->global_revision;
    pool->digest = transaction->result_digest;
    pool->board_meta = prepared->board_meta;
    pool->token_flags = prepared->token_flags;
    pool->token_metric_count = prepared->token_metric_count;
    pool->token_selected_index = prepared->token_selected_index;
    pool->has_token_metrics = prepared->has_token_metrics;
    memset(pool->token_metrics, 0, sizeof(pool->token_metrics));
    if(prepared->token_metric_count > 0U) {
        memcpy(pool->token_metrics,
               prepared->token_metrics,
               prepared->token_metric_count * sizeof(*prepared->token_metrics));
    }
    pool->connection_baseline_pending = false;
    pool->has_baseline = true;
    pool->stale = false;
    rebuild_index(pool);
}

bool sv_task_pool_init(sv_task_pool_t *pool, uint8_t capacity)
{
    if(pool == NULL || capacity == 0 || capacity > SLASHVIBE_TASK_POOL_MAX_CAPACITY) return false;
    memset(pool, 0, sizeof(*pool));
    pool->slots = task_pool_calloc(capacity, sizeof(*pool->slots));
    if(pool->slots == NULL) return false;
    pool->capacity = capacity;
    memset(pool->index_slots, 0xFF, sizeof(pool->index_slots));
    return true;
}

void sv_task_pool_deinit(sv_task_pool_t *pool)
{
    if(pool == NULL) return;
    task_pool_free(pool->slots);
    memset(pool, 0, sizeof(*pool));
}

void sv_task_pool_reset(sv_task_pool_t *pool)
{
    if(pool == NULL || pool->slots == NULL) return;
    for(uint8_t slot = 0; slot < pool->capacity; ++slot) {
        if(pool->slots[slot].occupied) {
            pool->slots[slot].generation++;
            if(pool->slots[slot].generation == 0) pool->slots[slot].generation = 1;
        }
        pool->slots[slot].occupied = false;
        pool->slots[slot].task_revision = 0;
        memset(&pool->slots[slot].task, 0, sizeof(pool->slots[slot].task));
        memset(&pool->slots[slot].working_history, 0,
               sizeof(pool->slots[slot].working_history));
        memset(&pool->slots[slot].working_items, 0,
               sizeof(pool->slots[slot].working_items));
    }
    memset(&pool->reading, 0, sizeof(pool->reading));
    pool->count = 0;
    memset(pool->order, 0, sizeof(pool->order));
    memset(pool->index_keys, 0, sizeof(pool->index_keys));
    memset(pool->index_slots, 0xFF, sizeof(pool->index_slots));
    pool->selected_task_id = 0;
    pool->focused_task_id = 0;
    pool->projection_start_task_id = 0U;
    pool->projection_anchor_active = false;
    pool->projection_anchor_authority = 0U;
    pool->projection_anchor_epoch = 0U;
    pool->authority = 0;
    pool->epoch = 0;
    pool->revision = 0;
    pool->digest = 0;
    pool->board_meta = (sv_task_pool_board_meta_t){0};
    pool->token_flags = 0U;
    memset(pool->token_metrics, 0, sizeof(pool->token_metrics));
    pool->token_metric_count = 0U;
    pool->token_selected_index = 0xFFU;
    pool->has_token_metrics = false;
    pool->has_baseline = false;
    pool->stale = false;
}

bool sv_task_pool_copy_state(sv_task_pool_t *destination,
                             const sv_task_pool_t *source)
{
    if(destination == NULL || source == NULL || destination == source ||
       destination->slots == NULL || source->slots == NULL ||
       destination->capacity != source->capacity) {
        return false;
    }

    sv_task_pool_slot_t *destination_slots = destination->slots;
    memcpy(destination, source, sizeof(*destination));
    destination->slots = destination_slots;
    memcpy(destination->slots, source->slots,
           source->capacity * sizeof(*source->slots));
    for(uint8_t slot = 0U; slot < destination->capacity; ++slot) {
        if(destination->slots[slot].task.working_history != NULL) {
            destination->slots[slot].task.working_history =
                &destination->slots[slot].working_history;
        }
        if(destination->slots[slot].task.prompt_history != NULL) {
            destination->slots[slot].task.prompt_history =
                &destination->slots[slot].working_history;
        }
        if(destination->slots[slot].task.working_items != NULL) {
            destination->slots[slot].task.working_items =
                &destination->slots[slot].working_items;
        }
    }
    return true;
}

void sv_task_pool_mark_stale(sv_task_pool_t *pool, bool stale)
{
    if(pool != NULL) pool->stale = stale;
}

sv_task_pool_apply_status_t sv_task_pool_apply_checked(
    sv_task_pool_t *pool,
    const sv_task_pool_transaction_t *transaction,
    uint32_t *computed_digest)
{
    sv_task_pool_apply_status_t status = validate_transaction_header(pool, transaction);
    if(status != SV_TASK_POOL_APPLY_OK) return status;

    sv_task_pool_prepared_t prepared;
    status = prepare_membership(pool, transaction, &prepared);
    if(status != SV_TASK_POOL_APPLY_OK) return status;
    status = prepare_order_and_selection(pool, transaction, &prepared);
    if(status != SV_TASK_POOL_APPLY_OK) return status;

    const uint32_t digest = prepared_digest(&prepared, transaction->field_delta_format);
    if(computed_digest != NULL) *computed_digest = digest;
    if(digest != transaction->result_digest) {
        return SV_TASK_POOL_APPLY_DIGEST_MISMATCH;
    }

    prepare_slot_assignment(pool, &prepared);
    choose_projection_anchor(pool, transaction, &prepared);
    commit_prepared(pool, transaction, &prepared);
    return SV_TASK_POOL_APPLY_OK;
}

sv_task_pool_apply_status_t sv_task_pool_apply(
    sv_task_pool_t *pool, const sv_task_pool_transaction_t *transaction)
{
    return sv_task_pool_apply_checked(pool, transaction, NULL);
}

uint32_t sv_task_pool_result_digest(const sv_task_pool_t *pool,
                                    const sv_task_pool_transaction_t *transaction,
                                    sv_task_pool_apply_status_t *out_status)
{
    sv_task_pool_apply_status_t status = validate_transaction_header(pool, transaction);
    sv_task_pool_prepared_t prepared;
    if(status == SV_TASK_POOL_APPLY_OK) status = prepare_membership(pool, transaction, &prepared);
    if(status == SV_TASK_POOL_APPLY_OK) {
        status = prepare_order_and_selection(pool, transaction, &prepared);
    }
    if(out_status != NULL) *out_status = status;
    return status == SV_TASK_POOL_APPLY_OK ? prepared_digest(&prepared, transaction->field_delta_format) : 0;
}

bool sv_task_pool_find(const sv_task_pool_t *pool,
                       uint64_t task_id,
                       sv_task_pool_handle_t *out_handle)
{
    int16_t slot = slot_for_id(pool, task_id);
    if(slot < 0) return false;
    if(out_handle != NULL) {
        *out_handle = (sv_task_pool_handle_t){
            .slot = (uint8_t)slot,
            .generation = pool->slots[slot].generation,
            .task_id = task_id,
        };
    }
    return true;
}

bool sv_task_pool_handle_at(const sv_task_pool_t *pool,
                            uint8_t order_index,
                            sv_task_pool_handle_t *out_handle)
{
    if(pool == NULL || order_index >= pool->count) return false;
    return sv_task_pool_find(pool, pool->order[order_index], out_handle);
}

bool sv_task_pool_copy_task(const sv_task_pool_t *pool,
                            sv_task_pool_handle_t handle,
                            sv_host_task_t *out_task)
{
    if(pool == NULL || out_task == NULL || handle.slot >= pool->capacity) return false;
    const sv_task_pool_slot_t *slot = &pool->slots[handle.slot];
    if(!slot->occupied || slot->generation != handle.generation ||
       slot->task.task_id != handle.task_id) {
        return false;
    }
    *out_task = slot->task;
    return true;
}

uint8_t sv_task_pool_projection_start(const sv_task_pool_t *pool)
{
    if(pool == NULL || pool->count == 0U) return 0U;
    uint64_t focus = pool->focused_task_id != 0U ?
        pool->focused_task_id : pool->selected_task_id;
    uint64_t order[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    uint8_t count = sv_task_pool_projection_order(pool, order);
    int16_t index = -1, start = 0;
    for(uint8_t i = 0U; i < count; ++i) {
        if(order[i] == focus) index = i;
        if(pool->projection_anchor_active && order[i] == pool->projection_start_task_id) start = i;
    }
    if(start < 0) start = 0;
    int16_t maximum = pool->count > SLASHVIBE_HOSTLINK_MAX_CARDS ?
        pool->count - SLASHVIBE_HOSTLINK_MAX_CARDS : 0;
    if(start > maximum) start = maximum;
    if(index >= 0 && index < start) start = index;
    if(index >= start + SLASHVIBE_HOSTLINK_MAX_CARDS) {
        start = index - SLASHVIBE_HOSTLINK_MAX_CARDS + 1;
    }
    return (uint8_t)start;
}

bool sv_task_pool_set_focus(sv_task_pool_t *pool, uint64_t task_id)
{
    if(pool == NULL || (task_id != 0 && slot_for_id(pool, task_id) < 0)) return false;
    /* Retain one predecessor when focusing the leading cache edge. Local
     * focus moves need not update pool->focused_task_id, so it cannot be used
     * to infer the latest navigation direction. */
    uint64_t order[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    uint8_t count = sv_task_pool_projection_order(pool, order);
    uint8_t start = sv_task_pool_projection_start(pool);
    int16_t target_index = -1;
    for(uint8_t i = 0U; i < count; ++i) {
        if(order[i] == task_id) target_index = i;
    }
    if(target_index >= 0 && target_index <= start) {
        start = target_index > 0 ? (uint8_t)(target_index - 1) : 0U;
    } else if(target_index >= start + SLASHVIBE_HOSTLINK_MAX_CARDS - 1) {
        /* Keep the successor available for the downward third-row anchor. */
        start = (uint8_t)(target_index - SLASHVIBE_HOSTLINK_MAX_CARDS + 2);
    }
    pool->projection_start_task_id = pool->count > 0U ? order[start] : 0U;
    pool->focused_task_id = task_id;
    pool->projection_anchor_active = task_id != 0U && pool->has_baseline;
    pool->projection_anchor_authority = pool->projection_anchor_active ?
                                        pool->authority : 0U;
    pool->projection_anchor_epoch = pool->projection_anchor_active ?
                                    pool->epoch : 0U;
    start = sv_task_pool_projection_start(pool);
    pool->projection_start_task_id = pool->count > 0U ? order[start] : 0U;
    return true;
}

void sv_task_pool_invalidate_projection_anchor(sv_task_pool_t *pool)
{
    if(pool == NULL) return;
    pool->projection_start_task_id = 0U;
    pool->projection_anchor_active = false;
    pool->projection_anchor_authority = 0U;
    pool->projection_anchor_epoch = 0U;
    pool->focused_task_id = pool->selected_task_id;
    if(pool->focused_task_id == 0U && pool->count > 0U) {
        pool->focused_task_id = pool->order[0];
    }
}

void sv_task_pool_capture_projection_anchor(
    const sv_task_pool_t *pool,
    sv_task_pool_projection_anchor_t *out_anchor)
{
    if(out_anchor == NULL) return;
    *out_anchor = (sv_task_pool_projection_anchor_t){0};
    if(pool == NULL) return;
    out_anchor->task_id = pool->focused_task_id;
    out_anchor->start_task_id = pool->projection_start_task_id;
    out_anchor->active = pool->projection_anchor_active;
    out_anchor->authority = pool->projection_anchor_authority;
    out_anchor->epoch = pool->projection_anchor_epoch;
}

bool sv_task_pool_restore_projection_anchor(
    sv_task_pool_t *pool,
    const sv_task_pool_projection_anchor_t *anchor)
{
    if(pool == NULL || anchor == NULL ||
       (anchor->task_id != 0U && slot_for_id(pool, anchor->task_id) < 0)) {
        return false;
    }
    pool->focused_task_id = anchor->task_id;
    pool->projection_start_task_id = anchor->start_task_id;
    pool->projection_anchor_active = anchor->active;
    pool->projection_anchor_authority = anchor->authority;
    pool->projection_anchor_epoch = anchor->epoch;
    return true;
}

int16_t sv_task_pool_order_index(const sv_task_pool_t *pool, uint64_t task_id)
{
    if(pool == NULL || task_id == 0) return -1;
    for(uint8_t i = 0; i < pool->count; ++i) {
        if(pool->order[i] == task_id) return i;
    }
    return -1;
}

void sv_task_pool_catalog(const sv_task_pool_t *pool, sv_task_catalog_t *out)
{
    memset(out, 0, sizeof(*out));
    out->count = pool->count;
    out->authority = pool->authority;
    out->epoch = pool->epoch;
    for(uint8_t i = 0U; i < pool->count; ++i) {
        uint64_t id = pool->order[i];
        int slot = slot_for_id(pool, id);
        if(slot < 0) continue;
        out->entries[i] = (sv_task_catalog_entry_t){
            .task_id = id, .attention_version = pool->slots[slot].attention_version,
            .state = pool->slots[slot].task.state,
        };
        if(pool->reading.authority == pool->authority && pool->reading.epoch == pool->epoch) {
            for(uint8_t j = 0U; j < pool->reading.count; ++j) {
                if(pool->reading.records[j].task_id == out->entries[i].task_id &&
                   pool->reading.records[j].attention_version == out->entries[i].attention_version) {
                    out->entries[i].read_rank = pool->reading.records[j].read_rank;
                    break;
                }
            }
        }
    }
}

uint8_t sv_task_pool_projection_order(const sv_task_pool_t *pool, uint64_t *order)
{
    sv_task_catalog_t catalog;
    sv_task_pool_catalog(pool, &catalog);
    return sv_task_catalog_order(&catalog, &pool->reading, order);
}

void sv_task_pool_begin_connection(sv_task_pool_t *pool)
{
    if(pool != NULL) pool->connection_baseline_pending = true;
}
