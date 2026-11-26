#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "slashvibe_app_state.h"
#include "slashvibe_dashboard_host_sync.h"
#include "slashvibe_hostlink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SV_DASHBOARD_HOST_PROVIDER_INITIALIZER \
    {                                           \
        .sync = SV_DASHBOARD_HOST_SYNC_INITIALIZER, \
    }

typedef void *(*sv_dashboard_host_provider_calloc_cb_t)(size_t count,
                                                        size_t size,
                                                        void *user_ctx);
typedef void (*sv_dashboard_host_provider_free_cb_t)(void *ptr, void *user_ctx);

typedef struct {
    slashvibe_working_history_t *working_histories;
    slashvibe_working_items_t *working_items;
    char (*voice_transcripts)[SLASHVIBE_VOICE_TRANSCRIPT_MAX + 1];
} sv_dashboard_host_provider_storage_t;

typedef struct {
    sv_dashboard_host_sync_t sync;
    slashvibe_cards_state_t cards;
    slashvibe_cards_state_t capture_cards;
    sv_dashboard_host_provider_storage_t storage[2];
    slashvibe_hostlink_status_t captured_status;
    uint8_t active_storage;
    bool initialized;
    bool capture_ready;
    sv_dashboard_host_provider_free_cb_t free_cb;
    void *allocator_ctx;
} sv_dashboard_host_provider_t;

bool sv_dashboard_host_provider_init(sv_dashboard_host_provider_t *provider,
                                     const sv_app_workspace_t **out_workspace);
bool sv_dashboard_host_provider_init_with_allocator(
    sv_dashboard_host_provider_t *provider,
    const sv_app_workspace_t **out_workspace,
    sv_dashboard_host_provider_calloc_cb_t calloc_cb,
    sv_dashboard_host_provider_free_cb_t free_cb,
    void *allocator_ctx);
void sv_dashboard_host_provider_deinit(sv_dashboard_host_provider_t *provider);
/* try_read_cards Synchronous calls within the snapshot lock. The callback copies the required data, without re-entering the HostLink;
 * The capture and apply steps of the same provider must be performed in sequence. */
void sv_dashboard_host_provider_capture(slashvibe_hostlink_status_t status,
                                        const slashvibe_cards_state_t *cards,
                                        void *provider_ctx);
bool sv_dashboard_host_provider_apply_capture(
    sv_dashboard_host_provider_t *provider,
    const sv_app_workspace_t **out_workspace);

#ifdef __cplusplus
}
#endif
