#pragma once

#include <stdbool.h>
#include <string.h>
#include "sv_host_task_record.h"
#include "slashvibe_task_catalog.h"

#define SV_TASK_FRESH_CAPACITY 8U

/* The local display order is maintained for compatible inputs without a global task directory. */
typedef struct {
    uint64_t ids[SLASHVIBE_TASK_CATALOG_CAPACITY];
    uint8_t count;
    uint8_t fresh_count;
    bool initialized;
} sv_task_recency_t;

static inline uint8_t sv_task_recency_index(const sv_task_recency_t *recency,
                                           uint64_t id)
{
    for(uint8_t i = 0U; i < recency->count; ++i) {
        if(recency->ids[i] == id) return i;
    }
    return UINT8_MAX;
}

/* The existing protocol only includes the prompt content, without the user iteration ID. Only observable new instructions are accepted.
 * Status, replies, titles, duration, tasks, and host selection are not activated events.
 * For identical and unchanged historical windows, repeated instructions require clear identification of the iteration level from the upstream. */
static inline bool sv_task_prompt_changed(const sv_host_task_t *old,
                                          const sv_host_task_t *incoming)
{
    if(incoming->prompt_text[0] != '\0' &&
       strcmp(old->prompt_text, incoming->prompt_text) != 0) return true;
    const slashvibe_prompt_history_t *a = old->prompt_history;
    const slashvibe_prompt_history_t *b = incoming->prompt_history;
    if(!old->semantic_detail_lists || !incoming->semantic_detail_lists ||
       a == NULL || b == NULL || a->count == 0U || b->count == 0U ||
       a->count > SLASHVIBE_PROMPT_HISTORY_COUNT_MAX ||
       b->count > SLASHVIBE_PROMPT_HISTORY_COUNT_MAX) return false;
    if(b->count > a->count) return true;
    if(b->count != a->count) return false;
    for(uint8_t i = 0U; i < b->count; ++i) {
        if(strcmp(a->messages[i], b->messages[i]) != 0) return true;
    }
    return false;
}

/* The input is a complete catalog; the activated items are sorted in a stable secondary order by host.
 * The first baseline lacks a historical activation time; the Host order is retained. The first eight entries serve as the initial fresh zone.
 * Deletion will not automatically replenish non-fresh tasks into the fresh zone. */
static inline void sv_task_recency_sync(sv_task_recency_t *recency,
                                        const uint64_t *ids,
                                        const bool *activated,
                                        uint8_t count)
{
    if(count > SLASHVIBE_TASK_CATALOG_CAPACITY) return;
    if(!recency->initialized) {
        memcpy(recency->ids, ids, count * sizeof(*ids));
        recency->count = count;
        recency->fresh_count = count < SV_TASK_FRESH_CAPACITY ? count : SV_TASK_FRESH_CAPACITY;
        recency->initialized = true;
        return;
    }
    sv_task_recency_t next = {.initialized = true};
    bool promote[SLASHVIBE_TASK_CATALOG_CAPACITY] = {false};
    for(uint8_t i = 0U; i < count; ++i) {
        uint8_t previous = sv_task_recency_index(recency, ids[i]);
        promote[i] = previous == UINT8_MAX ||
            (previous >= recency->fresh_count && activated[i]);
    }
    for(uint8_t i = 0U; i < recency->count; ++i) {
        for(uint8_t j = 0U; j < count; ++j) {
            if(recency->ids[i] != ids[j]) continue;
            next.ids[next.count++] = ids[j];
            if(i < recency->fresh_count) ++next.fresh_count;
            break;
        }
    }
    /* Inverted insertion ensures that tasks of the same batch maintain the same Host order; the last task that is pushed out naturally becomes the first task in the historical area. */
    for(uint8_t i = count; i > 0U; --i) {
        uint8_t input = i - 1U;
        if(!promote[input]) continue;
        uint8_t previous = sv_task_recency_index(&next, ids[input]);
        if(previous != UINT8_MAX) {
            memmove(&next.ids[previous], &next.ids[previous + 1U],
                    (next.count - previous - 1U) * sizeof(*ids));
            --next.count;
        }
        memmove(&next.ids[1], &next.ids[0], next.count * sizeof(*ids));
        next.ids[0] = ids[input];
        ++next.count;
        if(next.fresh_count < SV_TASK_FRESH_CAPACITY) ++next.fresh_count;
    }
    *recency = next;
}
