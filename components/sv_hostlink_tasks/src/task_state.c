#include "sv_hostlink_fragments.h"
#include "slashvibe_hostlink_task_state.h"

#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#include "slashvibe_hostlink_protocol.h"
#include "slashvibe_hostlink_device_info.h"

enum {
    TASK_STATE_COMMON_HEADER_SIZE = 18,
    TASK_STATE_TRANSACTION_OFFSET = 18,
    TASK_STATE_OPERATIONS_OFFSET = 44,
    TASK_STATE_CRC_SIZE = 4,
    TASK_STATE_UPSERT_FIXED_BODY_SIZE = 32,
    TASK_STATE_REMOVE_BODY_SIZE = 12,
    TASK_STATE_ORDER_FIXED_BODY_SIZE = 4,
    TASK_STATE_SELECTION_BODY_SIZE = 8,
    TASK_STATE_BOARD_META_BODY_SIZE = 8,
    TASK_STATE_DETAIL_HISTORY_FIXED_BODY_SIZE = 12,
    TASK_STATE_DETAIL_FIXED_BODY_SIZE = 32,
    TASK_STATE_DETAIL_OPTION_HEADER_SIZE = 10,
    TASK_STATE_TOKEN_METRICS_FIXED_BODY_SIZE = 4,
    TASK_STATE_TOKEN_METRIC_ROW_FIXED_SIZE = 78,
    TASK_STATE_WORKING_ITEMS_FIXED_BODY_SIZE = 12,
    TASK_STATE_WORKING_ITEM_HEADER_SIZE = 4,
    TASK_STATE_DETAIL_HISTORY_MAX_RECORDS =
        SLASHVIBE_WORKING_MESSAGE_COUNT_MAX,
};

static int64_t read_le_i64(const uint8_t *data)
{
    return (int64_t)slashvibe_hostlink_read_le64(data);
}

static void *task_state_calloc(size_t count, size_t size)
{
#ifdef ESP_PLATFORM
    return heap_caps_calloc(count, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return calloc(count, size);
#endif
}

static void task_state_free(void *memory)
{
#ifdef ESP_PLATFORM
    heap_caps_free(memory);
#else
    free(memory);
#endif
}

static bool valid_utf8_text(const uint8_t *text, uint16_t length)
{
    uint16_t offset = 0;
    while(offset < length) {
        uint8_t first = text[offset++];
        if(first == 0U) return false;
        if(first < 0x80U) continue;

        uint8_t continuation_count;
        uint32_t codepoint;
        uint32_t minimum;
        if((first & 0xE0U) == 0xC0U) {
            continuation_count = 1U;
            codepoint = first & 0x1FU;
            minimum = 0x80U;
        } else if((first & 0xF0U) == 0xE0U) {
            continuation_count = 2U;
            codepoint = first & 0x0FU;
            minimum = 0x800U;
        } else if((first & 0xF8U) == 0xF0U) {
            continuation_count = 3U;
            codepoint = first & 0x07U;
            minimum = 0x10000U;
        } else {
            return false;
        }
        if((uint32_t)offset + continuation_count > length) return false;
        for(uint8_t i = 0; i < continuation_count; ++i) {
            uint8_t continuation = text[offset++];
            if((continuation & 0xC0U) != 0x80U) return false;
            codepoint = (codepoint << 6U) | (continuation & 0x3FU);
        }
        if(codepoint < minimum || codepoint > 0x10FFFFU ||
           (codepoint >= 0xD800U && codepoint <= 0xDFFFU)) {
            return false;
        }
    }
    return true;
}

static bool copy_text(char *destination,
                      size_t destination_size,
                      const uint8_t *source,
                      uint16_t length)
{
    if(length >= destination_size || !valid_utf8_text(source, length)) return false;
    if(length > 0U) memcpy(destination, source, length);
    destination[length] = '\0';
    return true;
}

static bool parse_upsert(const uint8_t *body,
                         uint16_t body_len,
                         uint32_t now_ms,
                         sv_task_pool_operation_t *operation)
{
    if(body_len < TASK_STATE_UPSERT_FIXED_BODY_SIZE ||
       slashvibe_hostlink_read_le32(body + 12) != SLASHVIBE_TASK_STATE_FIELD_MASK_V1 ||
       slashvibe_hostlink_read_le16(body + 18) != 0U) {
        return false;
    }

    uint64_t task_id = slashvibe_hostlink_read_le64(body);
    uint32_t task_revision = slashvibe_hostlink_read_le32(body + 8);
    uint8_t provider = body[16];
    uint8_t state = body[17];
    uint16_t title_len = slashvibe_hostlink_read_le16(body + 24);
    uint16_t progress_len = slashvibe_hostlink_read_le16(body + 26);
    uint16_t prompt_len = slashvibe_hostlink_read_le16(body + 28);
    uint16_t reply_len = slashvibe_hostlink_read_le16(body + 30);
    uint32_t text_len = (uint32_t)title_len + progress_len + prompt_len + reply_len;
    if(body_len != 32U + text_len || task_id == 0U || task_revision == 0U ||
       provider > SV_HOST_PROVIDER_CODEX_APP ||
       state > SLASHVIBE_BOARD_ERROR || title_len > 95U || progress_len > 128U ||
       prompt_len > 160U || reply_len > SV_REPLY_TEXT_MAX) {
        return false;
    }

    memset(operation, 0, sizeof(*operation));
    operation->kind = SV_TASK_POOL_OP_UPSERT;
    operation->task_id = task_id;
    operation->task_revision = task_revision;
    sv_host_task_t *task = &operation->task;
    task->working_history = &operation->working_history;
    task->has_task = true;
    task->task_id = task_id;
    task->provider = (sv_host_provider_t)provider;
    task->state = (sv_host_task_state_t)state;
    task->elapsed_seconds = slashvibe_hostlink_read_le32(body + 20);
    task->last_update_ms = now_ms;
    const uint8_t *text = body + 32;
    if(!copy_text(task->title, sizeof(task->title), text, title_len) ||
       !copy_text(task->progress_text, sizeof(task->progress_text),
                  text + title_len, progress_len) ||
       !copy_text(task->prompt_text, sizeof(task->prompt_text),
                  text + title_len + progress_len, prompt_len) ||
       !copy_text(task->reply_text, sizeof(task->reply_text),
                  text + title_len + progress_len + prompt_len, reply_len)) {
        return false;
    }
    return true;
}

static void inherit_task_extensions(const sv_task_pool_t *pool,
                                    sv_task_pool_operation_t *operation)
{
    if(pool == NULL || operation == NULL || operation->task_id == 0U) return;
    sv_task_pool_handle_t handle;
    if(!sv_task_pool_find(pool, operation->task_id, &handle) ||
       handle.slot >= pool->capacity ||
       !pool->slots[handle.slot].occupied ||
       pool->slots[handle.slot].generation != handle.generation) {
        return;
    }
    operation->working_history = pool->slots[handle.slot].working_history;
    operation->task.working_history = &operation->working_history;
    operation->working_items = pool->slots[handle.slot].working_items;
    operation->task.semantic_detail_lists =
        pool->slots[handle.slot].task.semantic_detail_lists;
    if(operation->task.semantic_detail_lists) {
        operation->task.prompt_history = &operation->working_history;
        operation->task.working_items = &operation->working_items;
    }
    operation->task.waiting = pool->slots[handle.slot].task.waiting;
    operation->task.detail_context_item_count =
        pool->slots[handle.slot].task.detail_context_item_count;
    memcpy(operation->task.detail_context_items,
           pool->slots[handle.slot].task.detail_context_items,
           sizeof(operation->task.detail_context_items));
}

static bool parse_detail_history(const uint8_t *body,
                                 uint16_t body_len,
                                 sv_task_pool_operation_t *operations,
                                 uint16_t operation_count)
{
    if(body_len < TASK_STATE_DETAIL_HISTORY_FIXED_BODY_SIZE || operations == NULL) {
        return false;
    }
    uint64_t task_id = slashvibe_hostlink_read_le64(body);
    uint8_t record_count = body[8];
    if(task_id == 0U || record_count > TASK_STATE_DETAIL_HISTORY_MAX_RECORDS ||
       body[9] != 0U || slashvibe_hostlink_read_le16(body + 10U) != 0U) {
        return false;
    }

    sv_task_pool_operation_t *operation = NULL;
    for(uint16_t i = 0; i < operation_count; ++i) {
        if(operations[i].kind == SV_TASK_POOL_OP_UPSERT &&
           operations[i].task_id == task_id) {
            operation = &operations[i];
            break;
        }
    }
    if(operation == NULL) return false;

    uint16_t offset = TASK_STATE_DETAIL_HISTORY_FIXED_BODY_SIZE;
    slashvibe_working_history_t *history = &operation->working_history;
    memset(history, 0, sizeof(*history));
    operation->task.working_history = history;
    operation->task.prompt_history = history;
    for(uint8_t i = 0; i < record_count; ++i) {
        if(offset + 2U > body_len) return false;
        uint16_t length = slashvibe_hostlink_read_le16(body + offset);
        offset += 2U;
        if(length == 0U || length > SV_HOST_WORKING_MESSAGE_MAX ||
           offset + length > body_len ||
           !copy_text(history->messages[i],
                      sizeof(history->messages[i]),
                      body + offset,
                      length)) {
            return false;
        }
        history->count++;
        offset += length;
    }
    return offset == body_len;
}

static bool parse_working_items(const uint8_t *body,
                                uint16_t body_len,
                                sv_task_pool_operation_t *operations,
                                uint16_t operation_count)
{
    if(body == NULL || operations == NULL ||
       body_len < TASK_STATE_WORKING_ITEMS_FIXED_BODY_SIZE) {
        return false;
    }
    uint64_t task_id = slashvibe_hostlink_read_le64(body);
    uint8_t item_count = body[8];
    if(task_id == 0U || item_count > SLASHVIBE_WORKING_ITEM_COUNT_MAX ||
       body[9] != 0U || slashvibe_hostlink_read_le16(body + 10U) != 0U) {
        return false;
    }

    sv_task_pool_operation_t *operation = NULL;
    for(uint16_t i = 0; i < operation_count; ++i) {
        if(operations[i].kind == SV_TASK_POOL_OP_UPSERT &&
           operations[i].task_id == task_id) {
            operation = &operations[i];
            break;
        }
    }
    if(operation == NULL) return false;

    slashvibe_working_items_t *items = &operation->working_items;
    memset(items, 0, sizeof(*items));
    uint16_t offset = TASK_STATE_WORKING_ITEMS_FIXED_BODY_SIZE;
    for(uint8_t i = 0; i < item_count; ++i) {
        if(offset + TASK_STATE_WORKING_ITEM_HEADER_SIZE > body_len) return false;
        uint8_t kind = body[offset];
        uint8_t state = body[offset + 1U];
        uint16_t text_len = slashvibe_hostlink_read_le16(body + offset + 2U);
        offset += TASK_STATE_WORKING_ITEM_HEADER_SIZE;
        if(kind < SLASHVIBE_WORKING_ITEM_PLAN ||
           kind > SLASHVIBE_WORKING_ITEM_PROGRESS ||
           state > SLASHVIBE_WORKING_ITEM_FAILED || text_len == 0U ||
           text_len > SLASHVIBE_WORKING_ITEM_TEXT_MAX ||
           offset + text_len > body_len) {
            return false;
        }
        items->items[i].kind = (slashvibe_working_item_kind_t)kind;
        items->items[i].state = (slashvibe_working_item_state_t)state;
        if(!copy_text(items->items[i].text,
                      sizeof(items->items[i].text),
                      body + offset,
                      text_len)) {
            return false;
        }
        items->count++;
        offset += text_len;
    }
    operation->task.semantic_detail_lists = true;
    operation->task.working_items = items;
    operation->task.prompt_history = &operation->working_history;
    return offset == body_len;
}

static bool parse_task_detail(const uint8_t *body,
                              uint16_t body_len,
                              sv_task_pool_operation_t *operations,
                              uint16_t operation_count)
{
    if(body == NULL || operations == NULL ||
       body_len < TASK_STATE_DETAIL_FIXED_BODY_SIZE) return false;

    uint64_t task_id = slashvibe_hostlink_read_le64(body);
    const uint8_t *detail = body + 8U;
    uint8_t kind = detail[1];
    uint8_t option_count = detail[2];
    uint8_t context_count = detail[3];
    uint64_t waiting_id = slashvibe_hostlink_read_le64(detail + 4U);
    uint64_t selected_option_id = slashvibe_hostlink_read_le64(detail + 12U);
    uint16_t question_len = slashvibe_hostlink_read_le16(detail + 20U);
    if(task_id == 0U || detail[0] != 1U || kind > 2U ||
       slashvibe_hostlink_read_le16(detail + 22U) != 0U ||
       context_count > SV_HOST_DETAIL_CONTEXT_MAX ||
       question_len > SV_HOST_WAITING_QUESTION_MAX ||
       TASK_STATE_DETAIL_FIXED_BODY_SIZE + (uint32_t)question_len > body_len) {
        return false;
    }
    if(kind == 0U || kind == 2U) {
        if(option_count != 0U || waiting_id != 0U ||
           selected_option_id != 0U || question_len != 0U) return false;
    } else if(option_count < SV_HOST_MIN_WAITING_OPTIONS ||
              option_count > SV_HOST_MAX_WAITING_OPTIONS ||
              waiting_id == 0U || question_len == 0U) {
        return false;
    }

    sv_task_pool_operation_t *operation = NULL;
    for(uint16_t i = 0; i < operation_count; ++i) {
        if(operations[i].kind == SV_TASK_POOL_OP_UPSERT &&
           operations[i].task_id == task_id) {
            operation = &operations[i];
            break;
        }
    }
    if(operation == NULL) return false;

    sv_host_task_t *task = &operation->task;
    memset(&task->waiting, 0, sizeof(task->waiting));
    task->waiting.can_open_host_session = kind == 2U;
    memset(task->detail_context_items, 0, sizeof(task->detail_context_items));
    task->detail_context_item_count = 0U;
    uint16_t offset = TASK_STATE_DETAIL_FIXED_BODY_SIZE;
    if(kind == 1U) {
        task->waiting.has_waiting = true;
        task->waiting.waiting_id = waiting_id;
        task->waiting.selected_option_id = selected_option_id;
        task->waiting.option_count = option_count;
        if(!copy_text(task->waiting.question,
                      sizeof(task->waiting.question),
                      body + offset,
                      question_len)) return false;
    }
    offset += question_len;

    bool selected_found = selected_option_id == 0U;
    for(uint8_t i = 0; i < option_count; ++i) {
        if(offset + TASK_STATE_DETAIL_OPTION_HEADER_SIZE > body_len) return false;
        uint64_t option_id = slashvibe_hostlink_read_le64(body + offset);
        uint8_t option_kind = body[offset + 8U];
        uint8_t label_len = body[offset + 9U];
        if(option_id == 0U || option_kind > SV_HOST_WAITING_OPTION_NAVIGATION_BACK ||
           label_len == 0U || label_len > SV_HOST_WAITING_OPTION_LABEL_MAX ||
           offset + TASK_STATE_DETAIL_OPTION_HEADER_SIZE + label_len > body_len) {
            return false;
        }
        for(uint8_t prior = 0; prior < i; ++prior) {
            if(task->waiting.options[prior].option_id == option_id) return false;
        }
        sv_host_waiting_option_t *option = &task->waiting.options[i];
        option->option_id = option_id;
        option->kind = (sv_host_waiting_option_kind_t)option_kind;
        if(!copy_text(option->label,
                      sizeof(option->label),
                      body + offset + TASK_STATE_DETAIL_OPTION_HEADER_SIZE,
                      label_len)) return false;
        if(option_id == selected_option_id) selected_found = true;
        offset += TASK_STATE_DETAIL_OPTION_HEADER_SIZE + label_len;
    }
    if(!selected_found) return false;

    for(uint8_t i = 0; i < context_count; ++i) {
        if(offset + 2U > body_len) return false;
        uint16_t item_len = slashvibe_hostlink_read_le16(body + offset);
        offset += 2U;
        if(item_len == 0U || item_len > SV_HOST_DETAIL_CONTEXT_ITEM_MAX ||
           offset + item_len > body_len ||
           !copy_text(task->detail_context_items[i],
                      sizeof(task->detail_context_items[i]),
                      body + offset,
                      item_len)) return false;
        task->detail_context_item_count++;
        offset += item_len;
    }
    return offset == body_len;
}

bool sv_task_parse_token_metrics(const uint8_t *body,
                                uint16_t body_len,
                                uint16_t *out_flags,
                                slashvibe_token_metric_t *metrics,
                                uint8_t *out_count,
                                uint8_t *out_selected_index)
{
    if(body == NULL || body_len < TASK_STATE_TOKEN_METRICS_FIXED_BODY_SIZE ||
       out_flags == NULL || metrics == NULL || out_count == NULL ||
       out_selected_index == NULL) return false;

    uint8_t count = body[2];
    uint8_t selected_index = body[3];
    if(count > SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS ||
       (selected_index != 0xFFU && selected_index >= count)) return false;

    memset(metrics, 0,
           SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS * sizeof(*metrics));
    uint16_t offset = TASK_STATE_TOKEN_METRICS_FIXED_BODY_SIZE;
    for(uint8_t i = 0; i < count; ++i) {
        if(offset + 2U > body_len || body[offset] != 1U) return false;
        uint8_t row_len = body[offset + 1U];
        if(row_len < TASK_STATE_TOKEN_METRIC_ROW_FIXED_SIZE ||
           (uint32_t)offset + row_len > body_len) return false;
        const uint8_t *row = body + offset;
        uint8_t name_len = row[74];
        uint8_t unit_len = row[75];
        uint8_t source_len = row[76];
        uint16_t text_len = (uint16_t)name_len + unit_len + source_len;
        if(row[77] != 0U || name_len > SLASHVIBE_TOKEN_NAME_MAX ||
           unit_len > SLASHVIBE_TOKEN_UNIT_MAX ||
           source_len > SLASHVIBE_TOKEN_SOURCE_MAX ||
           TASK_STATE_TOKEN_METRIC_ROW_FIXED_SIZE + text_len != row_len ||
           row[10] > SLASHVIBE_PROVIDER_CODEX_APP ||
           row[11] > SLASHVIBE_TOKEN_BILLING_TOKEN_USAGE ||
           row[12] > SLASHVIBE_TOKEN_HEALTH_ERROR) return false;

        slashvibe_token_metric_t *metric = &metrics[i];
        metric->has_metric = true;
        metric->token_id = slashvibe_hostlink_read_le64(row + 2U);
        metric->provider = (slashvibe_provider_t)row[10];
        metric->billing_kind = (slashvibe_token_billing_kind_t)row[11];
        metric->health = (slashvibe_token_health_t)row[12];
        metric->flags = row[13];
        metric->updated_at_ms = slashvibe_hostlink_read_le64(row + 14U);
        metric->collapsed_milli = read_le_i64(row + 22U);
        metric->primary_milli = read_le_i64(row + 30U);
        metric->secondary_milli = read_le_i64(row + 38U);
        metric->daily_limit_milli = read_le_i64(row + 46U);
        metric->monthly_limit_milli = read_le_i64(row + 54U);
        metric->reset_at_ms = slashvibe_hostlink_read_le64(row + 62U);
        metric->window_seconds = slashvibe_hostlink_read_le32(row + 70U);
        const uint8_t *text = row + TASK_STATE_TOKEN_METRIC_ROW_FIXED_SIZE;
        if(!copy_text(metric->name, sizeof(metric->name), text, name_len) ||
           !copy_text(metric->unit, sizeof(metric->unit), text + name_len, unit_len) ||
           !copy_text(metric->source, sizeof(metric->source),
                      text + name_len + unit_len, source_len)) return false;
        offset += row_len;
    }
    if(offset != body_len) return false;
    *out_flags = slashvibe_hostlink_read_le16(body);
    *out_count = count;
    *out_selected_index = selected_index;
    return true;
}

static uint8_t nack_for_apply_status(sv_task_pool_apply_status_t status)
{
    switch(status) {
    case SV_TASK_POOL_APPLY_NO_BASELINE:
    case SV_TASK_POOL_APPLY_REVISION_GAP:
        return SLASHVIBE_HOSTLINK_NACK_STATE_REVISION_GAP;
    case SV_TASK_POOL_APPLY_EPOCH_MISMATCH:
        return SLASHVIBE_HOSTLINK_NACK_STATE_EPOCH_MISMATCH;
    case SV_TASK_POOL_APPLY_REVISION_CONFLICT:
    case SV_TASK_POOL_APPLY_DIGEST_MISMATCH:
        return SLASHVIBE_HOSTLINK_NACK_STATE_DIGEST_MISMATCH;
    case SV_TASK_POOL_APPLY_CAPACITY_EXCEEDED:
        return SLASHVIBE_HOSTLINK_NACK_TASK_CAPACITY_EXCEEDED;
    default:
        return SLASHVIBE_HOSTLINK_NACK_INVALID_TASK_TRANSACTION;
    }
}

static uint32_t detail_for_apply_status(const sv_task_pool_t *pool,
                                        const sv_task_pool_transaction_t *transaction,
                                        sv_task_pool_apply_status_t status,
                                        uint32_t computed_digest)
{
    switch(status) {
    case SV_TASK_POOL_APPLY_NO_BASELINE:
    case SV_TASK_POOL_APPLY_REVISION_GAP:
        return pool->revision;
    case SV_TASK_POOL_APPLY_EPOCH_MISMATCH:
        return pool->epoch;
    case SV_TASK_POOL_APPLY_REVISION_CONFLICT:
        return pool->digest;
    case SV_TASK_POOL_APPLY_DIGEST_MISMATCH:
        return computed_digest;
    case SV_TASK_POOL_APPLY_CAPACITY_EXCEEDED:
        return transaction->result_task_count;
    default:
        return 0U;
    }
}

bool slashvibe_hostlink_task_state_apply(const uint8_t *payload,
                                         uint32_t payload_len,
                                         uint64_t frame_sequence,
                                         uint32_t now_ms,
                                         sv_task_pool_t *pool,
                                         slashvibe_task_state_result_t *out_result)
{
    sv_hostlink_message_t message = {.data = payload, .size = payload_len, .sequence = frame_sequence};
    slashvibe_hostlink_snapshot_parse_result_t parsed = sv_hostlink_verify_snapshot(&message);
    if(parsed != SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_OK) {
        if(out_result != NULL) *out_result = (slashvibe_task_state_result_t){
            .apply_status = SV_TASK_POOL_APPLY_INVALID_ARGUMENT,
            .nack_code = parsed == SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_CRC_MISMATCH ?
                SLASHVIBE_HOSTLINK_NACK_CRC32_MISMATCH : SLASHVIBE_HOSTLINK_NACK_INVALID_TASK_TRANSACTION,
        };
        return false;
    }
    return sv_task_state_apply_body(payload, payload_len, frame_sequence, now_ms, pool, out_result);
}

bool sv_task_state_apply_body(const uint8_t *payload,
                                         uint32_t payload_len,
                                         uint64_t frame_sequence,
                                         uint32_t now_ms,
                                         sv_task_pool_t *pool,
                                         slashvibe_task_state_result_t *out_result)
{
    slashvibe_task_state_result_t result = {
        .apply_status = SV_TASK_POOL_APPLY_INVALID_ARGUMENT,
        .nack_code = SLASHVIBE_HOSTLINK_NACK_INVALID_TASK_TRANSACTION,
    };
    if(out_result != NULL) *out_result = result;
    if(payload == NULL || pool == NULL || pool->slots == NULL ||
       payload_len < TASK_STATE_OPERATIONS_OFFSET + TASK_STATE_CRC_SIZE ||
       payload[0] != SLASHVIBE_TASK_STATE_VERSION ||
       payload[1] != SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD ||
       slashvibe_hostlink_read_le64(payload + 2) != frame_sequence ||
       slashvibe_hostlink_read_le16(payload + 20) !=
           SLASHVIBE_TASK_STATE_TRANSACTION_HEADER_SIZE ||
       payload[22] != SLASHVIBE_TASK_STATE_AUTHORITY_MAC ||
       payload[23] != SLASHVIBE_TASK_STATE_PLANE_VERSION) {
        return false;
    }
    uint16_t operation_count = slashvibe_hostlink_read_le16(payload + 36);
    uint16_t result_task_count = slashvibe_hostlink_read_le16(payload + 38);
    if((payload[18] != SV_TASK_POOL_TXN_FULL && payload[18] != SV_TASK_POOL_TXN_DELTA) ||
       payload[19] != 0U || slashvibe_hostlink_read_le32(payload + 24) == 0U ||
       slashvibe_hostlink_read_le32(payload + 32) == 0U ||
       operation_count > SLASHVIBE_TASK_STATE_MAX_WIRE_OPERATIONS ||
       result_task_count > pool->capacity) {
        if(result_task_count > pool->capacity) {
            result.nack_code = SLASHVIBE_HOSTLINK_NACK_TASK_CAPACITY_EXCEEDED;
            result.nack_detail = result_task_count;
        }
        if(out_result != NULL) *out_result = result;
        return false;
    }

    uint16_t mutation_capacity = operation_count < SLASHVIBE_TASK_POOL_MAX_OPERATIONS ?
        operation_count : SLASHVIBE_TASK_POOL_MAX_OPERATIONS;
    sv_task_pool_operation_t *task_operations = mutation_capacity == 0U ? NULL :
        task_state_calloc(mutation_capacity, sizeof(*task_operations));
    if(operation_count > 0U && task_operations == NULL) {
        result.nack_code = SLASHVIBE_HOSTLINK_NACK_INTERNAL_ERROR;
        if(out_result != NULL) *out_result = result;
        return false;
    }
    uint64_t order[SLASHVIBE_TASK_POOL_MAX_CAPACITY] = {0};
    uint16_t task_operation_count = 0;
    uint16_t order_count = 0;
    uint64_t selected_task_id = 0;
    sv_task_pool_board_meta_t board_meta = {0};
    bool has_order = false;
    bool has_selection = false;
    bool has_board_meta = false;
    uint16_t token_flags = 0U;
    slashvibe_token_metric_t token_metrics[SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS] = {0};
    uint8_t token_metric_count = 0U;
    uint8_t token_selected_index = 0xFFU;
    bool has_token_metrics = false;
    bool parsed = true;
    uint32_t offset = TASK_STATE_OPERATIONS_OFFSET;
    const uint32_t operations_end = payload_len - TASK_STATE_CRC_SIZE;

    for(uint16_t operation_index = 0; operation_index < operation_count; ++operation_index) {
        if(offset + SLASHVIBE_TASK_STATE_OPERATION_HEADER_SIZE > operations_end) {
            parsed = false;
            result.nack_detail = operation_index;
            break;
        }
        uint8_t code = payload[offset];
        uint8_t version = payload[offset + 1U];
        uint16_t flags = slashvibe_hostlink_read_le16(payload + offset + 2U);
        uint16_t total_length = slashvibe_hostlink_read_le16(payload + offset + 4U);
        if(version != 1U || flags != 0U ||
           total_length < SLASHVIBE_TASK_STATE_OPERATION_HEADER_SIZE ||
           offset + total_length > operations_end) {
            parsed = false;
            result.nack_detail = operation_index;
            break;
        }
        const uint8_t *body = payload + offset + SLASHVIBE_TASK_STATE_OPERATION_HEADER_SIZE;
        uint16_t body_len = total_length - SLASHVIBE_TASK_STATE_OPERATION_HEADER_SIZE;
        switch(code) {
        case 1U:
            if(task_operation_count >= mutation_capacity) {
                parsed = false;
                break;
            }
            parsed = parse_upsert(body, body_len, now_ms,
                                  &task_operations[task_operation_count]);
            if(parsed) {
                if(payload[18] == SV_TASK_POOL_TXN_DELTA) {
                    inherit_task_extensions(
                        pool,
                        &task_operations[task_operation_count]);
                }
                task_operation_count++;
            }
            break;
        case 2U:
            if(task_operation_count >= mutation_capacity || body_len != TASK_STATE_REMOVE_BODY_SIZE) {
                parsed = false;
                break;
            }
            task_operations[task_operation_count] = (sv_task_pool_operation_t){
                .kind = SV_TASK_POOL_OP_REMOVE,
                .task_id = slashvibe_hostlink_read_le64(body),
                .task_revision = slashvibe_hostlink_read_le32(body + 8U),
            };
            if(task_operations[task_operation_count].task_id == 0U ||
               task_operations[task_operation_count].task_revision == 0U) {
                result.nack_code = SLASHVIBE_HOSTLINK_NACK_STABLE_TASK_ID_REQUIRED;
                parsed = false;
            } else {
                task_operation_count++;
            }
            break;
        case 3U: {
            uint16_t count = body_len >= TASK_STATE_ORDER_FIXED_BODY_SIZE ?
                             slashvibe_hostlink_read_le16(body) : UINT16_MAX;
            if(has_order || body_len != TASK_STATE_ORDER_FIXED_BODY_SIZE + count * 8U ||
               slashvibe_hostlink_read_le16(body + 2U) != 0U || count > pool->capacity) {
                parsed = false;
                break;
            }
            for(uint16_t i = 0; i < count; ++i) {
                order[i] = slashvibe_hostlink_read_le64(body + 4U + i * 8U);
            }
            order_count = count;
            has_order = true;
            break;
        }
        case 4U:
            if(has_selection || body_len != TASK_STATE_SELECTION_BODY_SIZE) {
                parsed = false;
            } else {
                selected_task_id = slashvibe_hostlink_read_le64(body);
                has_selection = true;
            }
            break;
        case 5U:
            if(has_board_meta || body_len < TASK_STATE_BOARD_META_BODY_SIZE) {
                parsed = false;
            } else {
                board_meta = (sv_task_pool_board_meta_t){
                    .board_flags = slashvibe_hostlink_read_le16(body),
                    .hidden_count = slashvibe_hostlink_read_le16(body + 2U),
                    .token_flags = slashvibe_hostlink_read_le16(body + 4U),
                    .token_metric_count = slashvibe_hostlink_read_le16(body + 6U),
                };
                has_board_meta = parsed;
            }
            break;
        case 6U:
            parsed = parse_detail_history(body,
                                          body_len,
                                          task_operations,
                                          task_operation_count);
            break;
        case 7U:
            parsed = parse_task_detail(body,
                                       body_len,
                                       task_operations,
                                       task_operation_count);
            break;
        case 8U:
            if(has_token_metrics) {
                parsed = false;
            } else {
                parsed = sv_task_parse_token_metrics(body,
                                             body_len,
                                             &token_flags,
                                             token_metrics,
                                             &token_metric_count,
                                             &token_selected_index);
                has_token_metrics = parsed;
            }
            break;
        case 9U:
            parsed = parse_working_items(body,
                                         body_len,
                                         task_operations,
                                         task_operation_count);
            break;
        default:
            parsed = false;
            break;
        }
        if(!parsed) {
            if(result.nack_detail == 0U) result.nack_detail = operation_index;
            break;
        }
        offset += total_length;
    }

    if(parsed && offset != operations_end) parsed = false;
    if(parsed && payload[18] == SV_TASK_POOL_TXN_FULL &&
       (!has_order || !has_selection || !has_board_meta ||
        task_operation_count != result_task_count)) {
        parsed = false;
    }
    if(parsed) {
        for(uint16_t i = 0U; i < task_operation_count; ++i) {
            if(task_operations[i].kind == SV_TASK_POOL_OP_UPSERT &&
               task_operations[i].task.semantic_detail_lists &&
               task_operations[i].working_history.count >
                   SLASHVIBE_PROMPT_HISTORY_COUNT_MAX) {
                parsed = false;
                break;
            }
        }
    }
    if(!parsed) {
        task_state_free(task_operations);
        if(out_result != NULL) *out_result = result;
        return false;
    }

    sv_task_pool_transaction_t transaction = {
        .kind = (sv_task_pool_transaction_kind_t)payload[18],
        .authority = payload[22],
        .epoch = slashvibe_hostlink_read_le32(payload + 24),
        .base_revision = slashvibe_hostlink_read_le32(payload + 28),
        .global_revision = slashvibe_hostlink_read_le32(payload + 32),
        .result_digest = slashvibe_hostlink_read_le32(payload + 40),
        .result_task_count = result_task_count,
        .operations = task_operations,
        .operation_count = task_operation_count,
        .order = order,
        .order_count = order_count,
        .has_order = has_order,
        .selected_task_id = selected_task_id,
        .has_selection = has_selection,
        .board_meta = board_meta,
        .has_board_meta = has_board_meta,
        .token_flags = token_flags,
        .token_metrics = token_metrics,
        .token_metric_count = token_metric_count,
        .token_selected_index = token_selected_index,
        .has_token_metrics = has_token_metrics,
    };
    result.authority = transaction.authority;
    result.epoch = transaction.epoch;
    result.revision = transaction.global_revision;
    result.digest = transaction.result_digest;

    uint32_t computed_digest = 0;
    result.apply_status = sv_task_pool_apply_checked(pool, &transaction, &computed_digest);
    result.duplicate = result.apply_status == SV_TASK_POOL_APPLY_DUPLICATE;
    if(result.apply_status != SV_TASK_POOL_APPLY_OK && !result.duplicate) {
        result.nack_code = nack_for_apply_status(result.apply_status);
        result.nack_detail = detail_for_apply_status(pool, &transaction,
                                                     result.apply_status, computed_digest);
    } else {
        result.nack_code = 0U;
        result.nack_detail = 0U;
    }
    task_state_free(task_operations);
    if(out_result != NULL) *out_result = result;
    return result.apply_status == SV_TASK_POOL_APPLY_OK || result.duplicate;
}

static slashvibe_board_state_t host_state(sv_host_task_state_t state)
{
    switch(state) {
    case SV_HOST_TASK_IDLE: return SLASHVIBE_BOARD_IDLE;
    case SV_HOST_TASK_CHECK: return SLASHVIBE_BOARD_CHECK;
    case SV_HOST_TASK_INPUT: return SLASHVIBE_BOARD_INPUT;
    case SV_HOST_TASK_APPROVE: return SLASHVIBE_BOARD_APPROVE;
    case SV_HOST_TASK_ERROR: return SLASHVIBE_BOARD_ERROR;
    default: return SLASHVIBE_BOARD_RUN;
    }
}

static uint32_t working_history_hash(const slashvibe_working_history_t *history)
{
    if(history == NULL || history->count == 0U) return 0U;
    uint32_t hash = UINT32_C(2166136261);
    hash = (hash ^ history->count) * UINT32_C(16777619);
    uint8_t count = history->count < SLASHVIBE_WORKING_MESSAGE_COUNT_MAX ?
                    history->count : SLASHVIBE_WORKING_MESSAGE_COUNT_MAX;
    for(uint8_t i = 0; i < count; ++i) {
        const uint8_t *text = (const uint8_t *)history->messages[i];
        while(*text != 0U) hash = (hash ^ *text++) * UINT32_C(16777619);
        hash = (hash ^ UINT8_C(0xFF)) * UINT32_C(16777619);
    }
    return hash;
}

static uint32_t working_items_hash(const slashvibe_working_items_t *items)
{
    if(items == NULL || items->count == 0U) return 0U;
    uint32_t hash = UINT32_C(2166136261);
    uint8_t count = items->count < SLASHVIBE_WORKING_ITEM_COUNT_MAX ?
                    items->count : SLASHVIBE_WORKING_ITEM_COUNT_MAX;
    hash = (hash ^ count) * UINT32_C(16777619);
    for(uint8_t i = 0; i < count; ++i) {
        hash = (hash ^ (uint8_t)items->items[i].kind) * UINT32_C(16777619);
        hash = (hash ^ (uint8_t)items->items[i].state) * UINT32_C(16777619);
        const uint8_t *text = (const uint8_t *)items->items[i].text;
        while(*text != 0U) hash = (hash ^ *text++) * UINT32_C(16777619);
        hash = (hash ^ UINT8_C(0xFF)) * UINT32_C(16777619);
    }
    return hash;
}

void slashvibe_hostlink_task_state_project(const sv_task_pool_t *pool,
                                           uint64_t snapshot_sequence,
                                           uint32_t now_ms,
                                           slashvibe_card_state_t *selected_card,
                                           slashvibe_cards_state_t *cards)
{
    if(selected_card == NULL || cards == NULL) return;
    memset(selected_card, 0, sizeof(*selected_card));
    memset(cards, 0, sizeof(*cards));
    cards->mode = SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD;
    cards->snapshot_sequence = snapshot_sequence;
    cards->last_update_ms = now_ms;
    cards->selected_index = 0xFFU;
    if(pool != NULL && pool->has_token_metrics) {
        cards->token_flags = pool->token_flags;
        cards->token_metric_count = pool->token_metric_count;
        cards->token_selected_index = pool->token_selected_index;
        memcpy(cards->token_metrics,
               pool->token_metrics,
               pool->token_metric_count * sizeof(*pool->token_metrics));
    }
    if(pool == NULL || pool->count == 0U) return;

    sv_task_pool_catalog(pool, &cards->task_catalog);
    uint64_t order[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    (void)sv_task_pool_projection_order(pool, order);
    uint64_t preferred_id = pool->focused_task_id != 0U ? pool->focused_task_id : pool->selected_task_id;
    uint8_t start = sv_task_pool_projection_start(pool);
    uint8_t visible = pool->count - start;
    if(visible > SLASHVIBE_HOSTLINK_MAX_CARDS) visible = SLASHVIBE_HOSTLINK_MAX_CARDS;
    cards->has_cards = visible > 0U;
    cards->count = visible;

    for(uint8_t i = 0; i < visible; ++i) {
        sv_task_pool_handle_t handle;
        if(!sv_task_pool_find(pool, order[start + i], &handle) ||
           handle.slot >= pool->capacity || !pool->slots[handle.slot].occupied ||
           pool->slots[handle.slot].generation != handle.generation) {
            continue;
        }
        const sv_host_task_t *task = &pool->slots[handle.slot].task;
        slashvibe_card_state_t *card = &cards->cards[i];
        card->has_card = true;
        card->task_id = task->task_id;
        card->provider = task->provider;
        card->board_state = host_state(task->state);
        card->elapsed_seconds = task->elapsed_seconds;
        card->snapshot_sequence = snapshot_sequence;
        card->last_update_ms = now_ms;
        memcpy(card->title, task->title, sizeof(card->title) - 1U);
        memcpy(card->progress_text, task->progress_text, sizeof(card->progress_text) - 1U);
        memcpy(card->prompt_text, task->prompt_text, sizeof(card->prompt_text) - 1U);
        memcpy(card->reply_text, task->reply_text, sizeof(card->reply_text) - 1U);
        card->semantic_detail_lists = task->semantic_detail_lists;
        card->prompt_history = task->prompt_history;
        card->working_items = task->working_items;
        card->working_items_hash = working_items_hash(task->working_items);
        card->working_history = task->working_history;
        card->working_history_hash = working_history_hash(task->working_history);
        card->detail_context_item_count = task->detail_context_item_count;
        memcpy(card->detail_context_items,
               task->detail_context_items,
               sizeof(card->detail_context_items));
        card->waiting.has_waiting = task->waiting.has_waiting;
        card->waiting.question_type = task->waiting.question_type;
        card->waiting.right_action = task->waiting.right_action;
        card->waiting.draft = task->waiting.draft;
        card->waiting.can_go_back = task->waiting.can_go_back;
        card->waiting.can_skip = task->waiting.can_skip;
        card->waiting.completing_on_mac = task->waiting.completing_on_mac;
        card->waiting.question_index = task->waiting.question_index;
        card->waiting.question_total = task->waiting.question_total;
        card->waiting.can_open_host_session =
            task->waiting.can_open_host_session;
        card->waiting.waiting_id = task->waiting.waiting_id;
        card->waiting.selected_option_id = task->waiting.selected_option_id;
        card->waiting.option_count = task->waiting.option_count;
        memcpy(card->waiting.question,
               task->waiting.question,
               sizeof(card->waiting.question));
        for(uint8_t option_index = 0;
            option_index < task->waiting.option_count &&
            option_index < SLASHVIBE_HOSTLINK_MAX_WAITING_OPTIONS;
            ++option_index) {
            card->waiting.options[option_index].option_id =
                task->waiting.options[option_index].option_id;
            card->waiting.options[option_index].kind =
                (slashvibe_waiting_option_kind_t)
                    task->waiting.options[option_index].kind;
            memcpy(card->waiting.options[option_index].label,
                   task->waiting.options[option_index].label,
                   sizeof(card->waiting.options[option_index].label));
        }
        if(task->task_id == preferred_id) cards->selected_index = i;
    }
    if(cards->selected_index == 0xFFU) cards->selected_index = 0U;
    *selected_card = cards->cards[cards->selected_index];
}

static slashvibe_task_state_focus_result_t
reproject_focus(
    sv_task_pool_t *pool,
    uint64_t current_task_id,
    int8_t direction,
    bool absolute,
    uint64_t snapshot_sequence,
    uint32_t now_ms,
    slashvibe_card_state_t *selected_card,
    slashvibe_cards_state_t *cards,
    uint64_t *out_target_task_id)
{
    if(out_target_task_id != NULL) *out_target_task_id = 0U;
    if(pool == NULL || selected_card == NULL || cards == NULL ||
       !pool->has_baseline || pool->stale ||
       (!absolute && direction != -1 && direction != 1)) {
        return SLASHVIBE_TASK_STATE_FOCUS_UNAVAILABLE;
    }

    uint64_t order[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    (void)sv_task_pool_projection_order(pool, order);
    int16_t current_index = -1;
    for(uint8_t i = 0U; i < pool->count; ++i) {
        if(order[i] == current_task_id) { current_index = i; break; }
    }
    int16_t target_index = absolute ? current_index : current_index + direction;
    if(current_index < 0) return SLASHVIBE_TASK_STATE_FOCUS_UNAVAILABLE;
    if(target_index < 0 || target_index >= pool->count) {
        return SLASHVIBE_TASK_STATE_FOCUS_GLOBAL_BOUNDARY;
    }

    sv_task_pool_projection_anchor_t previous_anchor;
    sv_task_pool_capture_projection_anchor(pool, &previous_anchor);
    uint64_t target_task_id = order[target_index];
    if(target_task_id == 0U ||
       !sv_task_pool_set_focus(pool, target_task_id)) {
        return SLASHVIBE_TASK_STATE_FOCUS_UNAVAILABLE;
    }
    slashvibe_hostlink_task_state_project(pool, snapshot_sequence, now_ms,
                                          selected_card, cards);
    if(!cards->has_cards || cards->selected_index >= cards->count ||
       cards->cards[cards->selected_index].task_id != target_task_id) {
        (void)sv_task_pool_restore_projection_anchor(pool, &previous_anchor);
        slashvibe_hostlink_task_state_project(pool, snapshot_sequence, now_ms,
                                              selected_card, cards);
        return SLASHVIBE_TASK_STATE_FOCUS_UNAVAILABLE;
    }

    if(out_target_task_id != NULL) *out_target_task_id = target_task_id;
    return SLASHVIBE_TASK_STATE_FOCUS_SHIFTED;
}

slashvibe_task_state_focus_result_t slashvibe_hostlink_task_state_reproject_focus(
    sv_task_pool_t *pool, uint64_t current_task_id, int8_t direction,
    uint64_t snapshot_sequence, uint32_t now_ms, slashvibe_card_state_t *selected_card,
    slashvibe_cards_state_t *cards, uint64_t *out_target_task_id)
{
    return reproject_focus(pool, current_task_id, direction, false, snapshot_sequence,
                           now_ms, selected_card, cards, out_target_task_id);
}

slashvibe_task_state_focus_result_t slashvibe_hostlink_task_state_reproject_target(
    sv_task_pool_t *pool, uint64_t task_id, uint64_t snapshot_sequence, uint32_t now_ms,
    slashvibe_card_state_t *selected_card, slashvibe_cards_state_t *cards,
    uint64_t *out_target_task_id)
{
    return reproject_focus(pool, task_id, 0, true, snapshot_sequence,
                           now_ms, selected_card, cards, out_target_task_id);
}
