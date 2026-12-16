#pragma once

#include <string.h>
#include "sv_host_task_record.h"
#include "slashvibe_task_catalog.h"

/* Catalog follows the order in which tasks are submitted. Read-only information is used only for reminders. */
static inline uint8_t sv_task_catalog_order(const sv_task_catalog_t *catalog,
                                            const sv_task_read_state_t *reading,
                                            uint64_t *order)
{
    (void)reading;
    uint8_t count = catalog->count <= SLASHVIBE_TASK_CATALOG_CAPACITY ? catalog->count : 0U;
    for(uint8_t i = 0U; i < count; ++i) order[i] = catalog->entries[i].task_id;
    return count;
}

static inline bool sv_host_task_attention_content_equal(const sv_host_task_t *old, const sv_host_task_t *incoming)
{
    if(old->state != incoming->state || old->provider != incoming->provider ||
       strcmp(old->title, incoming->title) != 0 ||
       strcmp(old->prompt_text, incoming->prompt_text) != 0) return false;
    if(incoming->state == SV_HOST_TASK_CHECK) {
        return strcmp(old->reply_text, incoming->reply_text) == 0 &&
               (incoming->reply_text[0] != '\0' ||
                strcmp(old->progress_text, incoming->progress_text) == 0);
    }
    if(incoming->state != SV_HOST_TASK_INPUT && incoming->state != SV_HOST_TASK_APPROVE) {
        return true;
    }
    const sv_host_waiting_t *left = &old->waiting;
    const sv_host_waiting_t *right = &incoming->waiting;
    if(left->question_type != right->question_type || left->right_action != right->right_action ||
       left->has_waiting != right->has_waiting ||
       left->can_open_host_session != right->can_open_host_session ||
       left->can_skip != right->can_skip ||
       left->can_go_back != right->can_go_back ||
       left->completing_on_mac != right->completing_on_mac ||
       left->question_index != right->question_index ||
       left->question_total != right->question_total ||
       left->waiting_id != right->waiting_id ||
       left->option_count != right->option_count ||
       right->option_count > SV_HOST_MAX_WAITING_ROWS ||
       strcmp(left->question, right->question) != 0) return false;
    for(uint8_t i = 0U; i < right->option_count; ++i) {
        if(left->options[i].option_id != right->options[i].option_id ||
           left->options[i].kind != right->options[i].kind ||
           strcmp(left->options[i].label, right->options[i].label) != 0) return false;
    }
    /* Host-only approvals may have no structured waiting question. Their
     * visible prompt/progress/reply still identifies the current request. */
    return right->has_waiting ||
        (strcmp(old->reply_text, incoming->reply_text) == 0 &&
         strcmp(old->progress_text, incoming->progress_text) == 0);
}
