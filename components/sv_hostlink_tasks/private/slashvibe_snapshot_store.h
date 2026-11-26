#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_hostlink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    slashvibe_card_state_t selected_card;
    slashvibe_cards_state_t cards;
    slashvibe_working_history_t working_histories[SLASHVIBE_HOSTLINK_MAX_CARDS];
    slashvibe_working_items_t working_items[SLASHVIBE_HOSTLINK_MAX_CARDS];
    char voice_transcripts[SLASHVIBE_HOSTLINK_MAX_CARDS]
                          [SLASHVIBE_VOICE_TRANSCRIPT_MAX + 1U];
    bool has_committed_snapshot;
} sv_snapshot_store_t;

void sv_snapshot_store_reset(sv_snapshot_store_t *store);
bool sv_snapshot_store_commit_projection(
    sv_snapshot_store_t *store,
    const sv_snapshot_store_t *active_store,
    const slashvibe_card_state_t *selected_card,
    const slashvibe_cards_state_t *cards);
slashvibe_hostlink_status_t sv_snapshot_store_copy_cards(
    const sv_snapshot_store_t *store,
    slashvibe_cards_state_t *out_cards);

#ifdef __cplusplus
}
#endif
