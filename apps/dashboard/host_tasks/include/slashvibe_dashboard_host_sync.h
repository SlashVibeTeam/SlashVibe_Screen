#pragma once

#include <stdbool.h>

#include "slashvibe_app_state.h"
#include "slashvibe_hostlink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SV_DASHBOARD_HOST_SYNC_INITIALIZER \
    { .has_shown_status = false }

typedef struct {
    bool has_shown_status;
    slashvibe_hostlink_status_t shown_status;
    slashvibe_cards_state_t shown_cards;
    sv_app_workspace_t workspace;
} sv_dashboard_host_sync_t;

void sv_dashboard_host_sync_init(sv_dashboard_host_sync_t *sync);
bool sv_dashboard_host_sync_update(sv_dashboard_host_sync_t *sync,
                                   slashvibe_hostlink_status_t status,
                                   const slashvibe_cards_state_t *cards,
                                   const sv_app_workspace_t **out_workspace);

#ifdef __cplusplus
}
#endif
