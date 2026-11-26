#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_HOSTLINK_FRESHNESS_FRESH = 0,
    SLASHVIBE_HOSTLINK_FRESHNESS_DISCONNECTED,
} slashvibe_hostlink_freshness_link_state_t;

typedef enum {
    SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_NONE = 0,
    SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_MARK_PROJECTION_UNAVAILABLE = 1U << 0,
    SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_MARK_POOL_STALE = 1U << 1,
    SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_RESET_SESSION = 1U << 2,
} slashvibe_hostlink_freshness_action_t;

typedef struct {
    uint32_t last_valid_rx_ms;
    bool usb_suspended;
    slashvibe_hostlink_freshness_link_state_t link_state;
} slashvibe_hostlink_freshness_t;

void slashvibe_hostlink_freshness_init(slashvibe_hostlink_freshness_t *freshness);
uint32_t slashvibe_hostlink_freshness_valid_report(
    slashvibe_hostlink_freshness_t *freshness,
    uint32_t now_ms);
uint32_t slashvibe_hostlink_freshness_new_session(
    slashvibe_hostlink_freshness_t *freshness);
uint32_t slashvibe_hostlink_freshness_protocol_rebind(
    slashvibe_hostlink_freshness_t *freshness);
uint32_t slashvibe_hostlink_freshness_snapshot_published(
    slashvibe_hostlink_freshness_t *freshness,
    uint32_t now_ms);
uint32_t slashvibe_hostlink_freshness_physical_disconnect(
    slashvibe_hostlink_freshness_t *freshness);
void slashvibe_hostlink_freshness_set_suspended(
    slashvibe_hostlink_freshness_t *freshness, bool suspended, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
