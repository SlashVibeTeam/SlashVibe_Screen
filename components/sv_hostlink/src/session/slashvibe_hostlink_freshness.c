#include "slashvibe_hostlink_freshness.h"

#include <stddef.h>

enum {
    SESSION_INVALIDATION_ACTIONS =
        SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_MARK_PROJECTION_UNAVAILABLE |
        SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_MARK_POOL_STALE |
        SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_RESET_SESSION,
    PROTOCOL_REBIND_ACTIONS =
        SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_MARK_POOL_STALE |
        SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_RESET_SESSION,
};

void slashvibe_hostlink_freshness_init(slashvibe_hostlink_freshness_t *freshness)
{
    if(freshness == NULL) return;
    freshness->last_valid_rx_ms = 0U;
    freshness->link_state = SLASHVIBE_HOSTLINK_FRESHNESS_DISCONNECTED;
    freshness->usb_suspended = false;
}

uint32_t slashvibe_hostlink_freshness_valid_report(
    slashvibe_hostlink_freshness_t *freshness,
    uint32_t now_ms)
{
    if(freshness == NULL) return SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_NONE;
    freshness->last_valid_rx_ms = now_ms;
    freshness->link_state = SLASHVIBE_HOSTLINK_FRESHNESS_FRESH;
    return SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_NONE;
}

uint32_t slashvibe_hostlink_freshness_new_session(
    slashvibe_hostlink_freshness_t *freshness)
{
    if(freshness == NULL) return SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_NONE;
    freshness->last_valid_rx_ms = 0U;
    freshness->link_state = SLASHVIBE_HOSTLINK_FRESHNESS_DISCONNECTED;
    return SESSION_INVALIDATION_ACTIONS;
}

uint32_t slashvibe_hostlink_freshness_protocol_rebind(
    slashvibe_hostlink_freshness_t *freshness)
{
    if(freshness == NULL) return SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_NONE;
    return PROTOCOL_REBIND_ACTIONS;
}

uint32_t slashvibe_hostlink_freshness_snapshot_published(
    slashvibe_hostlink_freshness_t *freshness,
    uint32_t now_ms)
{
    return slashvibe_hostlink_freshness_valid_report(freshness, now_ms);
}

uint32_t slashvibe_hostlink_freshness_physical_disconnect(
    slashvibe_hostlink_freshness_t *freshness)
{
    if(freshness != NULL) freshness->usb_suspended = false;
    return slashvibe_hostlink_freshness_new_session(freshness);
}

void slashvibe_hostlink_freshness_set_suspended(
    slashvibe_hostlink_freshness_t *freshness, bool suspended, uint32_t now_ms)
{
    if(freshness == NULL || freshness->usb_suspended == suspended) return;
    (void)now_ms;
    freshness->usb_suspended = suspended;
}
