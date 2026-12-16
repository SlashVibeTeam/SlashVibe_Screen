#include "interaction_queue.h"

#include "slashvibe_hostlink_protocol.h"

#include <string.h>

static bool matches(const sv_interaction_status_t *status, const uint8_t *body)
{
    return status->sequence && status->kind == body[1] &&
           status->sequence == slashvibe_hostlink_read_le32(body + 2) &&
           status->task == slashvibe_hostlink_read_le64(body + 6);
}

static void remove_item(sv_interaction_queue_t *queue, unsigned index)
{
    --queue->count;
    memmove(queue->items + index, queue->items + index + 1,
            (queue->count - index) * sizeof(queue->items[0]));
}

void sv_interaction_cancel(sv_interaction_queue_t *queue, sv_interaction_status_t *status)
{
    for (unsigned i = 0; i < queue->count; ++i) {
        if (matches(status, queue->items[i].payload)) {
            remove_item(queue, i);
            break;
        }
    }
    *status = (sv_interaction_status_t){0};
}

bool sv_interaction_admit(sv_interaction_queue_t *queue, const uint8_t *payload,
                          size_t length, uint32_t generation)
{
    if (queue->count == SV_INTERACTION_CAPACITY || !payload ||
        length < 22 || length > sizeof(queue->items[0].payload)) {
        return false;
    }
    sv_interaction_status_t action = {
        .task = slashvibe_hostlink_read_le64(payload + 6),
        .sequence = slashvibe_hostlink_read_le32(payload + 2),
        .kind = payload[1],
    };
    switch (action.kind) {
    case SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION:
        queue->open = action;
        break;
    case SLASHVIBE_INTERACTION_ACTION_SUBMIT_WAITING_OPTION:
    case SLASHVIBE_INTERACTION_ACTION_PREVIOUS_QUESTION:
    case SLASHVIBE_INTERACTION_ACTION_SKIP_QUESTION:
        if (action.kind == SLASHVIBE_INTERACTION_ACTION_SUBMIT_WAITING_OPTION && length == 35) {
            action.dictation_round = slashvibe_hostlink_read_le32(payload + 31);
        }
        queue->selection = action;
        break;
    case SLASHVIBE_INTERACTION_ACTION_RETURN_HOST_SESSION:
        /* The caller retires local control even if admission fails. */
        break;
    default:
        return false;
    }
    sv_pending_interaction_t *item = &queue->items[queue->count++];
    item->generation = generation;
    item->length = (uint8_t)length;
    memcpy(item->payload, payload, length);
    return true;
}

bool sv_interaction_pop(sv_interaction_queue_t *queue, sv_pending_interaction_t *out)
{
    if (!queue->count) {
        return false;
    }
    *out = queue->items[0];
    remove_item(queue, 0);
    return true;
}

sv_host_open_status_t sv_interaction_open_status(const sv_interaction_queue_t *queue,
                                                uint64_t task, uint32_t sequence)
{
    const sv_interaction_status_t *open = &queue->open;
    if (!sequence || open->task != task || open->sequence != sequence) {
        return SV_HOST_OPEN_PENDING;
    }
    if (open->failed) {
        return open->unconfirmed ? SV_HOST_OPEN_UNCONFIRMED : SV_HOST_OPEN_REJECTED;
    }
    return open->taken ? SV_HOST_OPEN_TAKEN : SV_HOST_OPEN_PENDING;
}

static void finish(sv_interaction_queue_t *queue, const uint8_t *body, uint8_t result)
{
    sv_interaction_status_t *status = body[1] == SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION ?
        &queue->open : &queue->selection;
    if (!matches(status, body) || status->failed || status->taken) {
        return;
    }
    if (result == 1 && status == &queue->open) {
        status->taken = true;
    } else if (result == 0 || (result == 2 && status->dictation_round)) {
        status->failed = true;
        status->missing_round = result == 2;
    }
}

void sv_interaction_result(sv_interaction_queue_t *queue, const uint8_t *body, size_t size)
{
    if (size == 15 && body[0] == 0x28) {
        finish(queue, body, body[14]);
    }
}

void sv_interaction_write_failed(sv_interaction_queue_t *queue, const sv_pending_interaction_t *item)
{
    /* A short write or a flush timeout leaves delivery uncertain. Publish one
     * failure for this operation only and never replay the user's decision. */
    sv_interaction_status_t *status = item->payload[1] == SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION ?
        &queue->open : &queue->selection;
    if (matches(status, item->payload) && !status->failed && !status->taken) {
        status->unconfirmed = true;
        status->failed = true;
    }
}
