#include "slashvibe_dashboard_host_sync.h"

#include <string.h>

#include "slashvibe_hostlink_adapter.h"

void sv_dashboard_host_sync_init(sv_dashboard_host_sync_t *sync)
{
    if(sync == NULL) return;
    memset(sync, 0, sizeof(*sync));
}

bool sv_dashboard_host_sync_update(sv_dashboard_host_sync_t *sync,
                                   slashvibe_hostlink_status_t status,
                                   const slashvibe_cards_state_t *cards,
                                   const sv_app_workspace_t **out_workspace)
{
    if(out_workspace != NULL) {
        *out_workspace = NULL;
    }
    if(sync == NULL) return false;

    bool changed = false;
    if(status != SLASHVIBE_HOSTLINK_DISCONNECTED) {
        changed = !sync->has_shown_status || sync->shown_status != status ||
                  !sv_hostlink_cards_content_equal(cards, &sync->shown_cards);
        if(changed) {
            sv_app_workspace_from_hostlink(&sync->workspace, status, cards);
        }
        if(changed ||
           (cards != NULL &&
            cards->snapshot_sequence != sync->shown_cards.snapshot_sequence)) {
            if(cards != NULL) {
                sync->shown_cards = *cards;
            } else {
                memset(&sync->shown_cards, 0, sizeof(sync->shown_cards));
            }
        }
        sync->shown_status = status;
        sync->has_shown_status = true;
    } else if(!sync->has_shown_status || sync->shown_status != status) {
        sv_app_workspace_from_hostlink(&sync->workspace, status, NULL);
        memset(&sync->shown_cards, 0, sizeof(sync->shown_cards));
        sync->shown_status = status;
        sync->has_shown_status = true;
        changed = true;
    }

    if(changed && out_workspace != NULL) {
        *out_workspace = &sync->workspace;
    }
    return changed;
}
