#pragma once

#include <stdbool.h>

#include "sv_hostlink_receiver.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Best-effort capture for the LVGL/UI task.  A pending HostLink publication
 * must never stall local animation or physical input; callers retry on their
 * next regular tick when the snapshot lock is busy.  The reader runs while
 * the snapshot lock is held and therefore must not re-enter HostLink. */
bool slashvibe_hostlink_try_read_cards(slashvibe_hostlink_cards_reader_t reader,
                                       void *user_ctx);

bool slashvibe_hostlink_state_init(void);
/* The timeout parameters are measured in milliseconds. 0 indicates attempting immediately, while UINT32_MAX indicates a failure. */
bool slashvibe_hostlink_state_ready_with_timeout(uint32_t timeout_ms,
                                                 bool *out_ready);
bool slashvibe_hostlink_state_stage_with_timeout(
    const slashvibe_card_state_t *card,
    const slashvibe_cards_state_t *cards,
    uint32_t timeout_ms);
void slashvibe_hostlink_state_confirm_staged(void);
void slashvibe_hostlink_state_abort_staged(void);
bool slashvibe_hostlink_state_mark_projection_unavailable_with_timeout(
    uint32_t timeout_ms);
bool slashvibe_hostlink_state_projection_ready_with_timeout(
    uint32_t timeout_ms,
    bool *out_ready);
bool slashvibe_hostlink_get_cards_status_with_timeout(
    slashvibe_cards_state_t *out,
    uint32_t timeout_ms,
    slashvibe_hostlink_status_t *out_status);
/* Do not assign or copy the task text; preserve the caller's output in case of failure. */
bool sv_hostlink_tasks_capture_summary(sv_hostlink_task_summary_t *summary,
                                       uint32_t timeout_ms,
                                       slashvibe_hostlink_status_t *status);
#ifdef SLASHVIBE_HOST_TEST
void slashvibe_hostlink_state_test_fail_next_stage(void);
bool slashvibe_hostlink_state_test_hold_mutex(void);
void slashvibe_hostlink_state_test_release_mutex(void);
#endif

#ifdef __cplusplus
}
#endif
