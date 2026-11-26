#include "slashvibe_snapshot_store.h"

#include <string.h>

static size_t bounded_text_length(const char *text, size_t capacity)
{
    size_t len = 0U;
    if(text == NULL) return 0U;
    while(len < capacity && text[len] != '\0') len++;
    return len;
}

static bool snapshot_is_coherent(const slashvibe_card_state_t *selected_card,
                                 const slashvibe_cards_state_t *cards)
{
    if(selected_card == NULL || cards == NULL ||
       cards->count > SLASHVIBE_HOSTLINK_MAX_CARDS) {
        return false;
    }
    if(!cards->has_cards || cards->count == 0U) {
        return !selected_card->has_card && !cards->has_cards &&
               cards->count == 0U && cards->selected_index == 0xFFU;
    }
    if(cards->selected_index >= cards->count || !selected_card->has_card) return false;

    const slashvibe_card_state_t *committed_selected =
        &cards->cards[cards->selected_index];
    if(!committed_selected->has_card ||
       selected_card->snapshot_sequence != cards->snapshot_sequence ||
       selected_card->task_id != committed_selected->task_id) {
        return false;
    }
    for(uint8_t i = 0U; i < cards->count; ++i) {
        if(cards->cards[i].waiting.option_count > SLASHVIBE_HOSTLINK_MAX_WAITING_OPTIONS ||
           !cards->cards[i].has_card ||
           cards->cards[i].snapshot_sequence != cards->snapshot_sequence) {
            return false;
        }
    }
    return true;
}

static void copy_owned_content(sv_snapshot_store_t *store)
{
    memset(store->working_histories, 0, sizeof(store->working_histories));
    memset(store->working_items, 0, sizeof(store->working_items));
    memset(store->voice_transcripts, 0, sizeof(store->voice_transcripts));

    uint8_t count = store->cards.count;
    if(count > SLASHVIBE_HOSTLINK_MAX_CARDS) count = SLASHVIBE_HOSTLINK_MAX_CARDS;
    for(uint8_t i = 0U; i < count; ++i) {
        slashvibe_card_state_t *card = &store->cards.cards[i];
        const slashvibe_working_history_t *history =
            card->prompt_history != NULL ?
                card->prompt_history : card->working_history;
        if(history != NULL) {
            store->working_histories[i] = *history;
        }
        if(card->working_history != NULL) {
            card->working_history = &store->working_histories[i];
        }
        if(card->prompt_history != NULL) {
            card->prompt_history = &store->working_histories[i];
        }
        if(card->working_items != NULL) {
            store->working_items[i] = *card->working_items;
            card->working_items = &store->working_items[i];
        }
        if(card->voice_transcript != NULL) {
            size_t len = bounded_text_length(card->voice_transcript,
                                             SLASHVIBE_VOICE_TRANSCRIPT_MAX);
            memcpy(store->voice_transcripts[i], card->voice_transcript, len);
            store->voice_transcripts[i][len] = '\0';
            card->voice_transcript = store->voice_transcripts[i];
        }
    }
    if(store->cards.selected_index < count) {
        store->selected_card = store->cards.cards[store->cards.selected_index];
    }
}

void sv_snapshot_store_reset(sv_snapshot_store_t *store)
{
    if(store == NULL) return;
    memset(store, 0, sizeof(*store));
    store->cards.selected_index = 0xFFU;
}

bool sv_snapshot_store_commit_projection(
    sv_snapshot_store_t *store,
    const sv_snapshot_store_t *active_store,
    const slashvibe_card_state_t *selected_card,
    const slashvibe_cards_state_t *cards)
{
    if(store == NULL || selected_card == NULL || cards == NULL) return false;

    if(cards->mode == SLASHVIBE_SNAPSHOT_MODE_AUDIO_WAVEFORM) {
        if(active_store != NULL && active_store->has_committed_snapshot) {
            store->selected_card = active_store->selected_card;
            store->cards = active_store->cards;
        } else {
            memset(&store->selected_card, 0, sizeof(store->selected_card));
            memset(&store->cards, 0, sizeof(store->cards));
            store->cards.mode = SLASHVIBE_SNAPSHOT_MODE_BLANK;
            store->cards.selected_index = 0xFFU;
        }
        store->cards.voice_overlay = cards->voice_overlay;
    } else {
        if(!snapshot_is_coherent(selected_card, cards)) return false;
        store->selected_card = *selected_card;
        store->cards = *cards;
        if(active_store != NULL && active_store->has_committed_snapshot) {
            store->cards.voice_overlay = active_store->cards.voice_overlay;
        }
    }

    if(!snapshot_is_coherent(&store->selected_card, &store->cards)) return false;
    copy_owned_content(store);
    store->has_committed_snapshot = true;
    return true;
}

slashvibe_hostlink_status_t sv_snapshot_store_copy_cards(
    const sv_snapshot_store_t *store,
    slashvibe_cards_state_t *out_cards)
{
    if(store == NULL || !store->has_committed_snapshot) {
        if(out_cards != NULL) {
            memset(out_cards, 0, sizeof(*out_cards));
            out_cards->selected_index = 0xFFU;
        }
        return SLASHVIBE_HOSTLINK_DISCONNECTED;
    }
    if(out_cards != NULL) *out_cards = store->cards;
    return store->cards.has_cards && store->cards.count > 0U ?
           SLASHVIBE_HOSTLINK_HAS_CARD : SLASHVIBE_HOSTLINK_NO_AGENT;
}
