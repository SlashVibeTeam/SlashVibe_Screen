#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Address 1: docs/development/cross_device_protocol.md. */
#define SV_HOST_NAVIGATION_DETAIL_PAGE 1U

/* Presentation facts only: task_id identifies the visible detail, not a voice
 * destination. Mac owns any policy that consumes this observation. */
typedef struct {
    uint64_t generation;
    uint64_t task_id;
    uint64_t snapshot_sequence;
    uint32_t changed_at_ms;
    int32_t scroll_y;
    uint8_t page;
    uint8_t focus;
    uint8_t count;
} sv_host_navigation_context_t;

typedef struct {
    sv_host_navigation_context_t current;
    bool dirty;
    bool exhausted;
} sv_host_navigation_state_t;

void sv_host_navigation_init(sv_host_navigation_state_t *state);
bool sv_host_navigation_present(sv_host_navigation_state_t *state,
                                uint8_t page, uint8_t focus, uint8_t count,
                                int32_t scroll_y, uint64_t task_id,
                                uint64_t snapshot_sequence, uint32_t now_ms);
void sv_host_navigation_sent(sv_host_navigation_state_t *state, uint64_t generation);
/* Session-locked facade; UI publishes only after presentation succeeds. */
void slashvibe_hostlink_navigation_present(uint8_t page, uint8_t focus, uint8_t count,
                                         int32_t scroll_y, uint64_t task_id,
                                         uint64_t snapshot_sequence);

/* Last presentation on the UI task, independent of Mac feature negotiation. */
bool slashvibe_hostlink_last_presented(sv_host_navigation_context_t *out);
const char *sv_host_navigation_page_name(uint8_t page);
