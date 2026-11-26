#include "slashvibe_dashboard_joystick_hold.h"

#include <limits.h>
#include <string.h>

static uint32_t list_repeat_interval_ms(uint16_t completed_repeats)
{
    if(completed_repeats >= SV_DASHBOARD_NAV_HOLD_FAST_AFTER) {
        return SV_DASHBOARD_NAV_HOLD_FAST_REPEAT_MS;
    }
    if(completed_repeats >= SV_DASHBOARD_NAV_HOLD_ACCELERATE_AFTER) {
        return SV_DASHBOARD_NAV_HOLD_ACCELERATED_REPEAT_MS;
    }
    return SV_DASHBOARD_NAV_HOLD_REPEAT_MS;
}

void sv_dashboard_joystick_hold_start(sv_dashboard_joystick_hold_t *hold,
                                      uint32_t physical_key,
                                      uint32_t now_ms)
{
    if(hold == NULL) return;
    *hold = (sv_dashboard_joystick_hold_t) {
        .active = true,
        .physical_key = physical_key,
        .next_repeat_at_ms = now_ms + SV_DASHBOARD_JOYSTICK_HOLD_DELAY_MS,
    };
}

void sv_dashboard_joystick_hold_stop(sv_dashboard_joystick_hold_t *hold)
{
    if(hold == NULL) return;
    memset(hold, 0, sizeof(*hold));
}

bool sv_dashboard_joystick_hold_is_active(
    const sv_dashboard_joystick_hold_t *hold)
{
    return hold != NULL && hold->active;
}

bool sv_dashboard_joystick_hold_matches(
    const sv_dashboard_joystick_hold_t *hold,
    uint32_t physical_key,
    bool scroll_mode)
{
    return hold != NULL && hold->active &&
           hold->scroll_mode == scroll_mode &&
           hold->physical_key == physical_key;
}

bool sv_dashboard_joystick_hold_take_repeat(sv_dashboard_joystick_hold_t *hold,
                                            uint32_t now_ms,
                                            uint32_t *physical_key)
{
    if(hold == NULL || !hold->active ||
       (int32_t)(now_ms - hold->next_repeat_at_ms) < 0) {
        return false;
    }
    if(physical_key != NULL) *physical_key = hold->physical_key;
    /* Advance from now: a stalled UI must never repay queued repeat debt. */
    if(hold->repeat_count < UINT16_MAX) ++hold->repeat_count;
    hold->next_repeat_at_ms = now_ms +
                              list_repeat_interval_ms(hold->repeat_count);
    return true;
}

void sv_dashboard_joystick_hold_start_scroll(
    sv_dashboard_joystick_hold_t *hold,
    uint32_t physical_key,
    uint32_t now_ms)
{
    if(hold == NULL) return;
    *hold = (sv_dashboard_joystick_hold_t) {
        .active = true,
        .scroll_mode = true,
        .physical_key = physical_key,
        .next_repeat_at_ms = now_ms +
                             SV_DASHBOARD_DETAIL_SCROLL_HOLD_DELAY_MS,
        .scroll_last_at_ms = now_ms +
                             SV_DASHBOARD_DETAIL_SCROLL_HOLD_DELAY_MS,
    };
}

bool sv_dashboard_joystick_hold_is_scroll(
    const sv_dashboard_joystick_hold_t *hold)
{
    return hold != NULL && hold->active && hold->scroll_mode;
}

bool sv_dashboard_joystick_hold_take_scroll_delta(
    sv_dashboard_joystick_hold_t *hold,
    uint32_t now_ms,
    uint32_t *delta_y)
{
    if(delta_y != NULL) *delta_y = 0U;
    if(!sv_dashboard_joystick_hold_is_scroll(hold) ||
       (int32_t)(now_ms - hold->next_repeat_at_ms) < 0) {
        return false;
    }

    uint32_t elapsed_ms = now_ms - hold->scroll_last_at_ms;
    hold->scroll_last_at_ms = now_ms;
    if(elapsed_ms > SV_DASHBOARD_DETAIL_SCROLL_MAX_FRAME_MS) {
        elapsed_ms = SV_DASHBOARD_DETAIL_SCROLL_MAX_FRAME_MS;
    }
    uint64_t scaled = (uint64_t)elapsed_ms *
                      SV_DASHBOARD_DETAIL_SCROLL_HOLD_SPEED_PX_PER_SEC +
                      hold->scroll_remainder_ms;
    uint32_t delta = (uint32_t)(scaled / 1000U);
    hold->scroll_remainder_ms = (uint32_t)(scaled % 1000U);
    if(delta_y != NULL) *delta_y = delta;
    return delta > 0U;
}
