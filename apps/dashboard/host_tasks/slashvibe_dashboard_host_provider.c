#include "slashvibe_dashboard_host_provider.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

#include "slashvibe_hostlink_adapter.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

static const char *TAG = "dashboard_provider";

static void dashboard_host_provider_log(slashvibe_hostlink_status_t status,
                                        const slashvibe_cards_state_t *cards)
{
    (void)TAG;
    if(status == SLASHVIBE_HOSTLINK_HAS_CARD && cards != NULL) {
        uint8_t selected = cards->selected_index < cards->count ? cards->selected_index : 0;
        const slashvibe_card_state_t *selected_card = cards->count > 0 ? &cards->cards[selected] : NULL;
        (void)selected_card;
        ESP_LOGD(TAG, "Display host cards status=%d count=%u selected=%u provider=%s state=%s title=\"%s\" seq=%llu",
                 status,
                 (unsigned)cards->count,
                 (unsigned)selected,
                 selected_card != NULL ? slashvibe_provider_name(selected_card->provider) : "Unknown",
                 selected_card != NULL ? slashvibe_board_state_name(selected_card->board_state) : "IDLE",
                 selected_card != NULL ? selected_card->title : "",
                 (unsigned long long)cards->snapshot_sequence);
    } else {
        ESP_LOGD(TAG, "Display placeholder status=%d title=%s",
                 status,
                 status == SLASHVIBE_HOSTLINK_NO_AGENT ? "No Agent Running" : "Disconnected");
    }
}

static void *provider_calloc(size_t count, size_t size, void *user_ctx)
{
    (void)user_ctx;
#ifdef ESP_PLATFORM
    void *ptr = heap_caps_calloc(count, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return ptr != NULL ? ptr : heap_caps_calloc(count, size, MALLOC_CAP_8BIT);
#else
    return calloc(count, size);
#endif
}

static void provider_free(void *ptr, void *user_ctx)
{
    (void)user_ctx;
#ifdef ESP_PLATFORM
    heap_caps_free(ptr);
#else
    free(ptr);
#endif
}

static size_t bounded_length(const char *text, size_t maximum)
{
    size_t length = 0U;
    if(text == NULL) return 0U;
    while(length < maximum && text[length] != '\0') ++length;
    return length;
}

static void copy_owned_cards(slashvibe_cards_state_t *destination,
                             const slashvibe_cards_state_t *source,
                             const sv_dashboard_host_provider_storage_t *storage)
{
    *destination = *source;
    uint8_t count = destination->count;
    if(count > SLASHVIBE_HOSTLINK_MAX_CARDS) count = SLASHVIBE_HOSTLINK_MAX_CARDS;
    for(uint8_t i = 0; i < count; ++i) {
        slashvibe_card_state_t *card = &destination->cards[i];
        const slashvibe_card_state_t *source_card = &source->cards[i];
        const slashvibe_working_history_t *history =
            source_card->prompt_history != NULL ?
                source_card->prompt_history : source_card->working_history;
        if(history != NULL) {
            storage->working_histories[i] = *history;
        } else {
            memset(&storage->working_histories[i], 0,
                   sizeof(storage->working_histories[i]));
        }
        if(source_card->working_history != NULL) {
            card->working_history = &storage->working_histories[i];
        } else {
            card->working_history = NULL;
        }
        card->prompt_history = source_card->prompt_history != NULL ?
            &storage->working_histories[i] : NULL;
        if(source_card->working_items != NULL) {
            storage->working_items[i] = *source_card->working_items;
            card->working_items = &storage->working_items[i];
        } else {
            memset(&storage->working_items[i], 0,
                   sizeof(storage->working_items[i]));
            card->working_items = NULL;
        }
        if(source_card->voice_transcript != NULL) {
            size_t length = bounded_length(source_card->voice_transcript,
                                           SLASHVIBE_VOICE_TRANSCRIPT_MAX);
            memcpy(storage->voice_transcripts[i], source_card->voice_transcript,
                   length);
            storage->voice_transcripts[i][length] = '\0';
            card->voice_transcript = storage->voice_transcripts[i];
        } else {
            storage->voice_transcripts[i][0] = '\0';
            card->voice_transcript = NULL;
        }
    }
}

static void rebind_snapshot_metadata(
    slashvibe_cards_state_t *destination,
    const slashvibe_cards_state_t *source)
{
    if(destination == NULL || source == NULL) return;
    destination->snapshot_sequence = source->snapshot_sequence;
    destination->last_update_ms = source->last_update_ms;
    destination->voice_overlay.snapshot_sequence =
        source->voice_overlay.snapshot_sequence;
    destination->voice_overlay.last_update_ms =
        source->voice_overlay.last_update_ms;
    uint8_t count = destination->count < source->count ?
        destination->count : source->count;
    if(count > SLASHVIBE_HOSTLINK_MAX_CARDS) {
        count = SLASHVIBE_HOSTLINK_MAX_CARDS;
    }
    for(uint8_t index = 0U; index < count; ++index) {
        destination->cards[index].snapshot_sequence =
            source->cards[index].snapshot_sequence;
        destination->cards[index].last_update_ms =
            source->cards[index].last_update_ms;
    }
}

static bool dashboard_host_provider_apply(sv_dashboard_host_provider_t *provider,
                                          slashvibe_hostlink_status_t status,
                                          const slashvibe_cards_state_t *cards,
                                          const sv_app_workspace_t **out_workspace)
{
    if(provider == NULL) {
        if(out_workspace != NULL) {
            *out_workspace = NULL;
        }
        return false;
    }

    const bool changed = sv_dashboard_host_sync_update(&provider->sync,
                                                       status,
                                                       cards,
                                                       out_workspace);
    if(changed) {
        dashboard_host_provider_log(status, cards);
    }
    return changed;
}

bool sv_dashboard_host_provider_init(sv_dashboard_host_provider_t *provider,
                                     const sv_app_workspace_t **out_workspace)
{
    return sv_dashboard_host_provider_init_with_allocator(provider,
                                                           out_workspace,
                                                           provider_calloc,
                                                           provider_free,
                                                           NULL);
}

bool sv_dashboard_host_provider_init_with_allocator(
    sv_dashboard_host_provider_t *provider,
    const sv_app_workspace_t **out_workspace,
    sv_dashboard_host_provider_calloc_cb_t calloc_cb,
    sv_dashboard_host_provider_free_cb_t free_cb,
    void *allocator_ctx)
{
    if(out_workspace != NULL) *out_workspace = NULL;
    if(provider == NULL) {
        return false;
    }
    memset(provider, 0, sizeof(*provider));
    if(calloc_cb == NULL || free_cb == NULL) return false;

    provider->free_cb = free_cb;
    provider->allocator_ctx = allocator_ctx;
    for(uint8_t i = 0; i < 2U; ++i) {
        provider->storage[i].working_histories = calloc_cb(
            SLASHVIBE_HOSTLINK_MAX_CARDS,
            sizeof(*provider->storage[i].working_histories), allocator_ctx);
        if(provider->storage[i].working_histories == NULL) {
            sv_dashboard_host_provider_deinit(provider);
            return false;
        }
        provider->storage[i].working_items = calloc_cb(
            SLASHVIBE_HOSTLINK_MAX_CARDS,
            sizeof(*provider->storage[i].working_items), allocator_ctx);
        if(provider->storage[i].working_items == NULL) {
            sv_dashboard_host_provider_deinit(provider);
            return false;
        }
        provider->storage[i].voice_transcripts = calloc_cb(
            SLASHVIBE_HOSTLINK_MAX_CARDS,
            sizeof(*provider->storage[i].voice_transcripts), allocator_ctx);
        if(provider->storage[i].voice_transcripts == NULL) {
            sv_dashboard_host_provider_deinit(provider);
            return false;
        }
    }

    sv_dashboard_host_sync_init(&provider->sync);
    provider->initialized = true;
    (void)dashboard_host_provider_apply(provider,
                                        SLASHVIBE_HOSTLINK_DISCONNECTED,
                                        NULL,
                                        out_workspace);
    return true;
}

void sv_dashboard_host_provider_deinit(sv_dashboard_host_provider_t *provider)
{
    if(provider == NULL) return;
    if(provider->free_cb != NULL) {
        for(uint8_t i = 0; i < 2U; ++i) {
            provider->free_cb(provider->storage[i].working_histories,
                              provider->allocator_ctx);
            provider->free_cb(provider->storage[i].working_items,
                              provider->allocator_ctx);
            provider->free_cb(provider->storage[i].voice_transcripts,
                              provider->allocator_ctx);
        }
    }
    memset(provider, 0, sizeof(*provider));
}

void sv_dashboard_host_provider_capture(slashvibe_hostlink_status_t status,
                                        const slashvibe_cards_state_t *cards,
                                        void *provider_ctx)
{
    sv_dashboard_host_provider_t *provider = provider_ctx;
    if(provider == NULL || !provider->initialized) return;

    /* The reader is invoked from the LVGL timer path. Avoid copying bounded
     * history, working-item and transcript payloads when only transport
     * metadata advanced; apply_capture() would discard that copy. Content
     * equality is intentional because legacy senders may reuse a sequence. */
    if(status != SLASHVIBE_HOSTLINK_DISCONNECTED && cards != NULL &&
       provider->sync.has_shown_status &&
       provider->sync.shown_status == status &&
       sv_hostlink_cards_content_equal(cards, &provider->cards)) {
        rebind_snapshot_metadata(&provider->cards, cards);
        rebind_snapshot_metadata(&provider->sync.shown_cards, cards);
        provider->captured_status = status;
        provider->capture_ready = false;
        return;
    }

    provider->captured_status = status;
    provider->capture_ready = true;
    memset(&provider->capture_cards, 0, sizeof(provider->capture_cards));
    if(status != SLASHVIBE_HOSTLINK_DISCONNECTED && cards != NULL) {
        uint8_t capture_storage = (uint8_t)(1U - provider->active_storage);
        copy_owned_cards(&provider->capture_cards, cards,
                         &provider->storage[capture_storage]);
    }
}

bool sv_dashboard_host_provider_apply_capture(
    sv_dashboard_host_provider_t *provider,
    const sv_app_workspace_t **out_workspace)
{
    if(out_workspace != NULL) *out_workspace = NULL;
    if(provider == NULL || !provider->initialized || !provider->capture_ready) {
        return false;
    }

    provider->capture_ready = false;
    const slashvibe_cards_state_t *cards =
        provider->captured_status != SLASHVIBE_HOSTLINK_DISCONNECTED ?
            &provider->capture_cards : NULL;
    const bool snapshot_advanced = cards != NULL &&
        cards->snapshot_sequence != provider->cards.snapshot_sequence;
    bool changed = dashboard_host_provider_apply(provider,
                                                  provider->captured_status,
                                                  cards,
                                                  out_workspace);
    if((changed || snapshot_advanced) && cards != NULL) {
        provider->active_storage = (uint8_t)(1U - provider->active_storage);
        provider->cards = provider->capture_cards;
        provider->sync.shown_cards = provider->cards;
    } else if(changed) {
        memset(&provider->cards, 0, sizeof(provider->cards));
    }
    return changed;
}
