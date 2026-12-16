#include "slashvibe_hostlink_task_state.h"
#include "slashvibe_hostlink_protocol.h"
#include "slashvibe_utf8.h"
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

enum { ADD_TASK_REQUIRED_FIELDS = 0x7e }; /* Task fields 2–7. */

typedef struct {
    const uint8_t *p;
    size_t left;
} cursor_t;

static const uint8_t *take(cursor_t *c, size_t n)
{
    if(n > c->left) return NULL;
    const uint8_t *data = c->p;
    c->p += n;
    c->left -= n;
    return data;
}

static bool text(char *dst, size_t capacity, const uint8_t *p, size_t n)
{
    return p && n < capacity && sv_utf8_copy(dst, capacity, p, n) == n;
}

static bool read_waiting(sv_host_waiting_t *w, cursor_t c)
{
    memset(w, 0, sizeof(*w));
    if(!c.left) return true;
    const uint8_t *h = take(&c, 12);
    if(!h) return false;
    w->waiting_id = slashvibe_hostlink_read_le64(h);
    w->question_type = h[8];
    w->right_action = h[9] & 0x7f;
    w->can_go_back = (h[9] & 0x80) != 0;
    if(!w->waiting_id || !w->question_type || w->question_type > 4 ||
       !w->right_action || w->right_action > 4) return false;
    size_t n = slashvibe_hostlink_read_le16(h + 10);
    if(!text(w->question, sizeof(w->question), take(&c, n), n)) return false;
    const uint8_t *count = take(&c, 1);
    if(!count || *count > SV_HOST_MAX_WAITING_OPTIONS ||
       ((w->question_type <= 2) != (*count != 0))) return false;
    w->has_waiting = true;
    w->can_open_host_session = w->question_type >= 3 && w->right_action == 4;
    w->option_count = *count;
    unsigned other = 0;
    for(unsigned i = 0; i < *count; ++i) {
        const uint8_t *option = take(&c, 11);
        if(!option || option[8] > 1) return false;
        sv_host_waiting_option_t *value = &w->options[i];
        value->option_id = slashvibe_hostlink_read_le64(option);
        if(!value->option_id) return false;
        for(unsigned j = 0; j < i; ++j)
            if(w->options[j].option_id == value->option_id) return false;
        if(option[8]) {
            if(other) return false;
            other = 1u << i;
        }
        value->kind = option[8] ? SV_HOST_WAITING_OPTION_OTHER : SV_HOST_WAITING_OPTION_NORMAL;
        n = slashvibe_hostlink_read_le16(option + 9);
        if(!text(value->label, sizeof(value->label), take(&c, n), n)) return false;
    }
    if(!c.left) return true;
    const uint8_t *draft = take(&c, 5);
    if(!draft || !draft[0] || draft[0] >= (1u << *count) ||
       (w->question_type == 1 && (draft[0] & (draft[0]-1)))) return false;
    w->draft.choices = draft[0];
    w->draft.dictation_round = slashvibe_hostlink_read_le32(draft+1);
    if(!(draft[0] & other)) return !w->draft.dictation_round && !c.left;
    return w->draft.dictation_round && c.left &&
           text(w->draft.text, sizeof(w->draft.text), c.p, c.left) &&
           sv_utf8_has_text(c.p, c.left);
}

static bool read_waiting_controls(sv_host_waiting_t *waiting, const uint8_t *p, size_t n)
{
    /* Field 8 replaces the entire question and has already cleared the extension. */
    if (n == 0) {
        return true;
    }
    if (!waiting->has_waiting || n != 6 || p[0] != 1 || (p[1] & ~0x07U)) {
        return false;
    }
    uint16_t index = slashvibe_hostlink_read_le16(p + 2);
    uint16_t total = slashvibe_hostlink_read_le16(p + 4);
    if (index == 0 || index > total) {
        return false;
    }
    waiting->can_skip = (p[1] & 1U) != 0;
    waiting->can_open_host_session = (p[1] & 2U) != 0;
    waiting->completing_on_mac = (p[1] & 4U) != 0;
    waiting->question_index = index;
    waiting->question_total = total;
    return true;
}

static bool field(sv_host_task_t *task, unsigned id, const uint8_t *p, size_t n)
{
    switch(id) {
    case 1:
        if (n != 1) {
            return false;
        }
        task->provider = (sv_host_provider_t)*p;
        return true;
    case 2:
        if(n != 1 || *p > SV_HOST_TASK_UNKNOWN) return false;
        task->state = (sv_host_task_state_t)*p;
        return true;
    case 3:
        if(n != 4) return false;
        task->elapsed_seconds = slashvibe_hostlink_read_le32(p);
        return true;
    case 4: return text(task->title, sizeof(task->title), p, n);
    case 5: return text(task->progress_text, sizeof(task->progress_text), p, n);
    case 6: return text(task->prompt_text, sizeof(task->prompt_text), p, n);
    case 7: return text(task->reply_text, sizeof(task->reply_text), p, n);
    case 8: return read_waiting(&task->waiting, (cursor_t){p, n});
    case 9: return read_waiting_controls(&task->waiting, p, n);
    default: return false;
    }
}

static bool read_task(cursor_t c, sv_task_pool_operation_t *op, const sv_task_pool_slot_t *original,
                      uint32_t now)
{
    const uint8_t *rev = take(&c, 4);
    if(!rev || !c.left) return false;
    op->kind = SV_TASK_POOL_OP_UPSERT;
    op->task_revision = slashvibe_hostlink_read_le32(rev);
    if(original) {
        op->task = original->task;
        op->working_history = original->working_history;
        op->working_items = original->working_items;
        op->task.working_history = &op->working_history;
        if(op->task.semantic_detail_lists) {
            op->task.prompt_history = &op->working_history;
            op->task.working_items = &op->working_items;
        }
    }
    op->task.has_task = true;
    op->task.task_id = op->task_id;
    op->task.last_update_ms = now;
    unsigned seen = 0, previous = 0;
    while(c.left) {
        const uint8_t *h = take(&c, 3);
        if (!h || h[0] <= previous || h[0] > 9 || (h[0] == 9 && previous != 8)) {
            return false;
        }
        previous = h[0];
        size_t n = slashvibe_hostlink_read_le16(h + 1);
        const uint8_t *data = take(&c, n);
        if(!data || !field(&op->task, previous, data, n)) return false;
        seen |= 1U << (previous - 1);
    }
    /* Field 1 defaults to zero for new tasks. Updates retain the committed provider when the field is absent. */
    return original || (seen & ADD_TASK_REQUIRED_FIELDS) == ADD_TASK_REQUIRED_FIELDS;
}

static bool next_op(cursor_t *c, unsigned *type, cursor_t *body)
{
    const uint8_t *h = take(c, 5);
    if(!h) return false;
    *type = h[0];
    body->left = slashvibe_hostlink_read_le32(h + 1);
    body->p = take(c, body->left);
    return body->p != NULL;
}

bool sv_task_state_apply_v6(const uint8_t *data, size_t size, uint64_t sequence, uint32_t now,
                            sv_task_pool_t *pool, slashvibe_task_state_result_t *result)
{
    *result = (slashvibe_task_state_result_t){.nack_code = SLASHVIBE_HOSTLINK_NACK_INVALID_TASK_TRANSACTION};
    if(size < 26 || data[0] != 6 || data[1] > 1 ||
       slashvibe_hostlink_read_le64(data + 2) != sequence) return false;
    bool full = data[1] == 0;
    sv_task_pool_transaction_t t = {
        .field_delta_format = true,
        .kind = full ? SV_TASK_POOL_TXN_FULL : SV_TASK_POOL_TXN_DELTA,
        .authority = SLASHVIBE_TASK_STATE_AUTHORITY_MAC, .epoch = pool->epoch ? pool->epoch : 1,
        .base_revision = slashvibe_hostlink_read_le32(data + 10),
        .global_revision = slashvibe_hostlink_read_le32(data + 14),
        .result_digest = slashvibe_hostlink_read_le32(data + 18),
        .result_task_count = full ? 0 : pool->count,
    };
    if(!t.global_revision || (full && t.base_revision)) return false;
    /* An authoritative full can repair a divergent baseline at the same revision.
       Exact replays are handled before staging. Publish the new epoch only on commit. */
    if(full && pool->has_baseline) {
        if(!++t.epoch) t.epoch = 1;
    }
    result->authority = t.authority;
    result->epoch = t.epoch;
    result->revision = t.global_revision;
    result->digest = t.result_digest;
    if(!full && (!pool->has_baseline || pool->connection_baseline_pending || pool->stale ||
                 t.base_revision != pool->revision || t.global_revision <= t.base_revision)) {
        result->nack_code = SLASHVIBE_HOSTLINK_NACK_STATE_REVISION_GAP;
        return false;
    }
    cursor_t ops = {data + 22, size - 26}, scan = ops, body;
    unsigned type, mutations = 0;
    while(scan.left) {
        if(!next_op(&scan, &type, &body) || type < 1 || type > 7) return false;
        if(type <= 3 && ++mutations > SLASHVIBE_TASK_POOL_MAX_OPERATIONS) {
            result->nack_code = SLASHVIBE_HOSTLINK_NACK_TASK_CAPACITY_EXCEEDED;
            return false;
        }
    }
#ifdef ESP_PLATFORM
    sv_task_pool_operation_t *items = heap_caps_calloc(mutations, sizeof(*items), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    sv_task_pool_operation_t *items = calloc(mutations, sizeof(*items));
#endif
    if(mutations && !items) {
        result->nack_code = SLASHVIBE_HOSTLINK_NACK_TASK_CAPACITY_EXCEEDED;
        return false;
    }
    t.operations = items;
    uint64_t order[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    slashvibe_token_metric_t metrics[SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS];
    bool ok = false;
    while(ops.left) {
        if(!next_op(&ops, &type, &body)) goto done;
        if(type == 4) {
            if(t.has_order || body.left % 8 || body.left / 8 > pool->capacity) goto done;
            t.has_order = true;
            t.order = order;
            t.order_count = body.left / 8;
            for(unsigned i = 0; i < t.order_count; ++i) order[i] = slashvibe_hostlink_read_le64(body.p + i * 8);
        } else if(type == 5) {
            if(t.has_selection || body.left != 8) goto done;
            t.has_selection = true;
            t.selected_task_id = slashvibe_hostlink_read_le64(body.p);
        } else if(type == 6) {
            if(t.has_token_metrics || body.left > UINT16_MAX ||
               !sv_task_parse_token_metrics(body.p, body.left, &t.token_flags, metrics,
                                            &t.token_metric_count, &t.token_selected_index)) goto done;
            t.token_metrics = metrics;
            t.has_token_metrics = true;
        } else if(type == 7) {
            if(t.has_board_meta || body.left != 4) goto done;
            t.has_board_meta = true;
            t.board_meta.board_flags = slashvibe_hostlink_read_le16(body.p);
            t.board_meta.hidden_count = slashvibe_hostlink_read_le16(body.p+2);
        } else {
            const uint8_t *id = take(&body, 8);
            if(!id) goto done;
            sv_task_pool_operation_t *op = &items[t.operation_count++];
            op->task_id = slashvibe_hostlink_read_le64(id);
            sv_task_pool_handle_t handle;
            bool exists = !full && sv_task_pool_find(pool, op->task_id, &handle);
            if(!op->task_id || exists != (type != 1)) goto done;
            if(type == 3) {
                if(body.left) goto done;
                op->kind = SV_TASK_POOL_OP_REMOVE;
                op->task_revision = pool->slots[handle.slot].task_revision;
                --t.result_task_count;
            } else {
                if(!read_task(body, op, exists ? &pool->slots[handle.slot] : NULL, now)) goto done;
                if(!exists) ++t.result_task_count;
            }
        }
    }
    if(full) t.has_board_meta = true;
    result->apply_status = sv_task_pool_apply_checked(pool, &t, NULL);
    ok = result->apply_status == SV_TASK_POOL_APPLY_OK;
    if(ok) result->nack_code = 0;
    else if(result->apply_status == SV_TASK_POOL_APPLY_DIGEST_MISMATCH)
        result->nack_code = SLASHVIBE_HOSTLINK_NACK_STATE_DIGEST_MISMATCH;
    else if(result->apply_status == SV_TASK_POOL_APPLY_CAPACITY_EXCEEDED)
        result->nack_code = SLASHVIBE_HOSTLINK_NACK_TASK_CAPACITY_EXCEEDED;
done:
    free(items);
    return ok;
}
