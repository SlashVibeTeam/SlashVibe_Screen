#include "slashvibe_hostlink_adapter.h"

#include <string.h>

static bool fixed_string_equal(const char *lhs, const char *rhs, size_t capacity)
{
    const char *lhs_end = memchr(lhs, '\0', capacity);
    const char *rhs_end = memchr(rhs, '\0', capacity);
    if((lhs_end == NULL) != (rhs_end == NULL)) return false;

    size_t compare_size = capacity;
    if(lhs_end != NULL) {
        compare_size = (size_t)(lhs_end - lhs) + 1U;
    }
    return memcmp(lhs, rhs, compare_size) == 0;
}

static bool waiting_content_equal(const slashvibe_waiting_state_t *lhs,
                                  const slashvibe_waiting_state_t *rhs)
{
    if(lhs->can_go_back != rhs->can_go_back || lhs->question_type != rhs->question_type || lhs->right_action != rhs->right_action ||
       lhs->has_waiting != rhs->has_waiting) return false;
    if(lhs->can_open_host_session != rhs->can_open_host_session ||
       lhs->can_skip != rhs->can_skip ||
       lhs->completing_on_mac != rhs->completing_on_mac ||
       lhs->question_index != rhs->question_index || lhs->question_total != rhs->question_total) {
        return false;
    }
    if(!lhs->has_waiting) return true;

    if(lhs->draft.choices != rhs->draft.choices || lhs->draft.dictation_round != rhs->draft.dictation_round ||
       !fixed_string_equal(lhs->draft.text, rhs->draft.text, sizeof(lhs->draft.text)) ||
       lhs->waiting_id != rhs->waiting_id ||
       lhs->selected_option_id != rhs->selected_option_id ||
       lhs->option_count != rhs->option_count ||
       !fixed_string_equal(lhs->question, rhs->question, sizeof(lhs->question))) {
        return false;
    }

    uint8_t option_count = lhs->option_count;
    if(option_count > SLASHVIBE_HOSTLINK_MAX_WAITING_OPTIONS) {
        option_count = SLASHVIBE_HOSTLINK_MAX_WAITING_OPTIONS;
    }
    for(uint8_t i = 0; i < option_count; ++i) {
        const slashvibe_waiting_option_t *a = &lhs->options[i];
        const slashvibe_waiting_option_t *b = &rhs->options[i];
        if(a->option_id != b->option_id || a->kind != b->kind ||
           !fixed_string_equal(a->label, b->label, sizeof(a->label))) {
            return false;
        }
    }
    return true;
}

static bool card_content_equal(const slashvibe_card_state_t *lhs,
                               const slashvibe_card_state_t *rhs)
{
    if(lhs == NULL || rhs == NULL) return lhs == rhs;

    if(lhs->has_card != rhs->has_card ||
       lhs->recording_view != rhs->recording_view ||
       lhs->voice_phase != rhs->voice_phase ||
       lhs->task_id != rhs->task_id ||
       lhs->provider != rhs->provider ||
       lhs->board_state != rhs->board_state ||
       (lhs->elapsed_seconds / 60U) != (rhs->elapsed_seconds / 60U) ||
       strcmp(lhs->title, rhs->title) != 0 ||
       strcmp(lhs->progress_text, rhs->progress_text) != 0 ||
       strcmp(lhs->prompt_text, rhs->prompt_text) != 0 ||
       strcmp(lhs->reply_text, rhs->reply_text) != 0 ||
       strcmp(lhs->voice_transcript != NULL ? lhs->voice_transcript : "",
              rhs->voice_transcript != NULL ? rhs->voice_transcript : "") != 0 ||
       lhs->semantic_detail_lists != rhs->semantic_detail_lists ||
       lhs->working_items_hash != rhs->working_items_hash ||
       lhs->working_history_hash != rhs->working_history_hash ||
       lhs->detail_context_item_count != rhs->detail_context_item_count ||
       !waiting_content_equal(&lhs->waiting, &rhs->waiting)) {
        return false;
    }

    uint8_t context_count = lhs->detail_context_item_count;
    if(context_count > SLASHVIBE_HOSTLINK_DETAIL_CONTEXT_MAX) {
        context_count = SLASHVIBE_HOSTLINK_DETAIL_CONTEXT_MAX;
    }
    for(uint8_t i = 0; i < context_count; ++i) {
        if(!fixed_string_equal(lhs->detail_context_items[i],
                               rhs->detail_context_items[i],
                               sizeof(lhs->detail_context_items[i]))) {
            return false;
        }
    }
    return true;
}

bool sv_hostlink_cards_content_equal(const slashvibe_cards_state_t *lhs,
                                     const slashvibe_cards_state_t *rhs)
{
    if(lhs == NULL || rhs == NULL) return lhs == rhs;

    /* Snapshot sequences identify accepted transport revisions. They are
       intentionally excluded from presentation equality. */
    if(lhs->task_catalog.count != rhs->task_catalog.count ||
       lhs->task_catalog.authority != rhs->task_catalog.authority ||
       lhs->task_catalog.epoch != rhs->task_catalog.epoch) return false;
    for(uint8_t i = 0U; i < lhs->task_catalog.count && i < SLASHVIBE_TASK_CATALOG_CAPACITY; ++i) {
        const sv_task_catalog_entry_t *a = &lhs->task_catalog.entries[i];
        const sv_task_catalog_entry_t *b = &rhs->task_catalog.entries[i];
        if(a->task_id != b->task_id || a->attention_version != b->attention_version ||
           a->state != b->state || a->read_rank != b->read_rank) return false;
    }
    if(lhs->has_cards != rhs->has_cards || lhs->mode != rhs->mode ||
       lhs->count != rhs->count ||
       lhs->selected_index != rhs->selected_index ||
       lhs->token_flags != rhs->token_flags ||
       lhs->token_metric_count != rhs->token_metric_count ||
       lhs->token_selected_index != rhs->token_selected_index ||
       lhs->voice_overlay.present != rhs->voice_overlay.present ||
       lhs->voice_overlay.target_task_id != rhs->voice_overlay.target_task_id ||
       lhs->voice_overlay.provider != rhs->voice_overlay.provider ||
       lhs->voice_overlay.phase != rhs->voice_overlay.phase ||
       lhs->voice_overlay.elapsed_seconds != rhs->voice_overlay.elapsed_seconds ||
       !fixed_string_equal(lhs->voice_overlay.transcript,
                           rhs->voice_overlay.transcript,
                           sizeof(lhs->voice_overlay.transcript))) {
        return false;
    }

    uint8_t metric_count = lhs->token_metric_count;
    if(metric_count > SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS) {
        metric_count = SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS;
    }
    for(uint8_t i = 0; i < metric_count; ++i) {
        const slashvibe_token_metric_t *a = &lhs->token_metrics[i];
        const slashvibe_token_metric_t *b = &rhs->token_metrics[i];
        if(a->has_metric != b->has_metric || a->token_id != b->token_id ||
           a->provider != b->provider || a->billing_kind != b->billing_kind ||
           a->health != b->health || a->flags != b->flags ||
           a->updated_at_ms != b->updated_at_ms ||
           a->collapsed_milli != b->collapsed_milli ||
           a->primary_milli != b->primary_milli ||
           a->secondary_milli != b->secondary_milli ||
           a->daily_limit_milli != b->daily_limit_milli ||
           a->monthly_limit_milli != b->monthly_limit_milli ||
           a->reset_at_ms != b->reset_at_ms || a->window_seconds != b->window_seconds ||
           strcmp(a->name, b->name) != 0 || strcmp(a->unit, b->unit) != 0 ||
           strcmp(a->source, b->source) != 0) {
            return false;
        }
    }

    uint8_t count = lhs->count;
    if(count > SLASHVIBE_HOSTLINK_MAX_CARDS) count = SLASHVIBE_HOSTLINK_MAX_CARDS;
    for(uint8_t i = 0; i < count; ++i) {
        if(!card_content_equal(&lhs->cards[i], &rhs->cards[i])) {
            return false;
        }
    }
    return true;
}
