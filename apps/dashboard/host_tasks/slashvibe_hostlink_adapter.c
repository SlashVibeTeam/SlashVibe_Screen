#include "slashvibe_hostlink_adapter.h"
#include "slashvibe_hostlink_adapter_map.h"

#include <string.h>

#include "slashvibe_utf8.h"

static void copy_text(char *dst, size_t dst_size, const char *src)
{
    size_t source_size = src != NULL ? strlen(src) : 0U;
    sv_utf8_copy(dst, dst_size, (const uint8_t *)src, source_size);
}

static uint64_t fallback_task_id(const slashvibe_card_state_t *card)
{
    /* Legacy snapshots do not carry the optional task_id extension. Keep a
       deterministic content identity so reorder/removal still behaves well.
       A title rename intentionally creates a new identity, and equal provider
       + title pairs can collide; native task_id always takes precedence. */
    uint64_t hash = 1469598103934665603ULL;
    hash ^= card != NULL ? (uint64_t)card->provider : 0ULL;
    hash *= 1099511628211ULL;
    const char *text = card != NULL ? card->title : "";
    while(*text != '\0') {
        hash ^= (uint8_t)*text++;
        hash *= 1099511628211ULL;
    }
    return hash != 0 ? hash : 1;
}

static sv_app_token_billing_kind_t map_billing(slashvibe_token_billing_kind_t billing)
{
    return billing <= SLASHVIBE_TOKEN_BILLING_TOKEN_USAGE ?
           (sv_app_token_billing_kind_t)billing : SV_APP_TOKEN_BILLING_UNKNOWN;
}

static sv_app_token_health_t map_health(slashvibe_token_health_t health)
{
    return health <= SLASHVIBE_TOKEN_HEALTH_ERROR ?
           (sv_app_token_health_t)health : SV_APP_TOKEN_HEALTH_UNKNOWN;
}

static void copy_token_metrics(sv_app_workspace_t *out,
                               const slashvibe_cards_state_t *cards)
{
    if(out == NULL || cards == NULL) return;
    out->metric_flags = cards->token_flags;
    out->metric_count = cards->token_metric_count > SLASHVIBE_APP_MAX_METRICS ?
                        SLASHVIBE_APP_MAX_METRICS : cards->token_metric_count;
    out->metric_selected_index =
        out->metric_count > 0 && cards->token_selected_index < out->metric_count ?
        cards->token_selected_index : 0xFF;
    for(uint8_t i = 0; i < out->metric_count; ++i) {
        const slashvibe_token_metric_t *src = &cards->token_metrics[i];
        sv_app_metric_t *metric = &out->metrics[i];
        metric->has_metric = src->has_metric;
        metric->token_id = src->token_id;
        metric->provider = sv_hostlink_adapter_provider_from_hostlink(src->provider);
        metric->billing_kind = map_billing(src->billing_kind);
        metric->health = map_health(src->health);
        metric->flags = src->flags;
        metric->updated_at_ms = src->updated_at_ms;
        metric->collapsed_milli = src->collapsed_milli;
        metric->primary_milli = src->primary_milli;
        metric->secondary_milli = src->secondary_milli;
        metric->daily_limit_milli = src->daily_limit_milli;
        metric->monthly_limit_milli = src->monthly_limit_milli;
        metric->reset_at_ms = src->reset_at_ms;
        metric->window_seconds = src->window_seconds;
        copy_text(metric->label, sizeof(metric->label), src->name);
        copy_text(metric->unit, sizeof(metric->unit), src->unit);
        copy_text(metric->source, sizeof(metric->source), src->source);
    }
}

void sv_app_workspace_from_hostlink(sv_app_workspace_t *out,
                                    slashvibe_hostlink_status_t status,
                                    const slashvibe_cards_state_t *cards)
{
    if(out == NULL) return;
    sv_app_connection_t connection = sv_hostlink_adapter_connection_from_status(status);
    sv_app_workspace_reset(out, connection);
    if(status != SLASHVIBE_HOSTLINK_DISCONNECTED && cards != NULL) {
        copy_token_metrics(out, cards);
        out->voice_overlay.present = cards->voice_overlay.present;
        out->voice_overlay.target_task_id = cards->voice_overlay.target_task_id;
        out->voice_overlay.provider = sv_hostlink_adapter_provider_from_hostlink(
            cards->voice_overlay.provider);
        out->voice_overlay.phase = (sv_host_voice_phase_t)cards->voice_overlay.phase;
        out->voice_overlay.elapsed_seconds = cards->voice_overlay.elapsed_seconds;
        out->voice_overlay.sequence = cards->voice_overlay.snapshot_sequence;
        out->voice_overlay.last_update_ms = cards->voice_overlay.last_update_ms;
        copy_text(out->voice_overlay.transcript,
                  sizeof(out->voice_overlay.transcript),
                  cards->voice_overlay.transcript);
    }

    if(status != SLASHVIBE_HOSTLINK_HAS_CARD || cards == NULL || !cards->has_cards || cards->count == 0) {
        return;
    }

    uint8_t count = sv_app_workspace_set_task_snapshot(out,
                                                       cards->count,
                                                       cards->selected_index,
                                                       cards->snapshot_sequence,
                                                       cards->last_update_ms);
    out->task_catalog = cards->task_catalog;

    for(uint8_t i = 0; i < count; ++i) {
        const slashvibe_card_state_t *src = &cards->cards[i];
        sv_host_task_t *task = &out->tasks[i];
        memset(task, 0, sizeof(*task));
        task->has_task = src->has_card;
        task->recording_view = src->recording_view;
        task->voice_phase = (sv_host_voice_phase_t)src->voice_phase;
        task->task_id = src->task_id != 0 ? src->task_id : fallback_task_id(src);
        task->provider = sv_hostlink_adapter_provider_from_hostlink(src->provider);
        task->state = sv_hostlink_adapter_task_state_from_hostlink(src->board_state);
        task->elapsed_seconds = src->elapsed_seconds;
        task->sequence = src->snapshot_sequence;
        task->last_update_ms = src->last_update_ms;
        copy_text(task->title, sizeof(task->title), src->title);
        copy_text(task->progress_text, sizeof(task->progress_text), src->progress_text);
        copy_text(task->prompt_text, sizeof(task->prompt_text), src->prompt_text);
        copy_text(task->reply_text, sizeof(task->reply_text), src->reply_text);
        task->voice_transcript = src->voice_transcript;
        task->semantic_detail_lists = src->semantic_detail_lists;
        task->prompt_history = src->prompt_history;
        task->working_items = src->working_items;
        task->working_history = src->working_history;
        task->detail_context_item_count = src->detail_context_item_count < SV_HOST_DETAIL_CONTEXT_MAX ?
                                          src->detail_context_item_count : SV_HOST_DETAIL_CONTEXT_MAX;
        for(uint8_t context_index = 0;
            context_index < task->detail_context_item_count;
            ++context_index) {
            copy_text(task->detail_context_items[context_index],
                      sizeof(task->detail_context_items[context_index]),
                      src->detail_context_items[context_index]);
        }
        task->waiting.has_waiting = src->waiting.has_waiting;
        task->waiting.question_type = src->waiting.question_type;
        task->waiting.right_action = src->waiting.right_action;
        task->waiting.draft = src->waiting.draft;
        task->waiting.can_skip = src->waiting.can_skip;
        task->waiting.completing_on_mac = src->waiting.completing_on_mac;
        task->waiting.question_index = src->waiting.question_index;
        task->waiting.question_total = src->waiting.question_total;
        task->waiting.can_go_back = src->waiting.can_go_back;
        task->waiting.can_open_host_session =
            src->waiting.can_open_host_session;
        task->waiting.waiting_id = src->waiting.waiting_id;
        task->waiting.selected_option_id = src->waiting.selected_option_id;
        task->waiting.option_count = src->waiting.option_count < SV_HOST_MAX_WAITING_OPTIONS ?
                                     src->waiting.option_count : SV_HOST_MAX_WAITING_OPTIONS;
        copy_text(task->waiting.question, sizeof(task->waiting.question), src->waiting.question);
        for(uint8_t option_index = 0;
            option_index < task->waiting.option_count;
            ++option_index) {
            const slashvibe_waiting_option_t *option = &src->waiting.options[option_index];
            sv_host_waiting_option_t *out_option = &task->waiting.options[option_index];
            out_option->option_id = option->option_id;
            switch(option->kind) {
            case SLASHVIBE_WAITING_OPTION_OTHER:
                out_option->kind = SV_HOST_WAITING_OPTION_OTHER;
                break;
            case SLASHVIBE_WAITING_OPTION_NAVIGATION_BACK:
                out_option->kind = SV_HOST_WAITING_OPTION_NAVIGATION_BACK;
                break;
            case SLASHVIBE_WAITING_OPTION_NORMAL:
            default:
                out_option->kind = SV_HOST_WAITING_OPTION_NORMAL;
                break;
            }
            copy_text(out_option->label, sizeof(out_option->label), option->label);
        }
        if(src->waiting.can_go_back) {
            /* The navigation row is local. Its visual identity cannot collide
             * with any of the six stable answer IDs and never goes on the wire. */
            uint64_t id = UINT64_MAX;
            for(unsigned i = 0; i < task->waiting.option_count;) {
                if(task->waiting.options[i].option_id == id) { --id; i = 0; }
                else ++i;
            }
            sv_host_waiting_option_t *back = &task->waiting.options[task->waiting.option_count++];
            back->option_id = id;
            back->kind = SV_HOST_WAITING_OPTION_NAVIGATION_BACK;
            copy_text(back->label, sizeof(back->label), "Back to previous question");
        }
    }
}
