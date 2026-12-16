#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_dashboard_scroll_policy.h"

/* Product-level commands accepted by the existing KEY command transport. */
#define SLASHVIBE_DASHBOARD_KEY_HOLD_UP 0x20001U
#define SLASHVIBE_DASHBOARD_KEY_HOLD_DOWN 0x20002U
#define SLASHVIBE_DASHBOARD_KEY_HOLD_STOP 0x20003U
#define SLASHVIBE_DASHBOARD_KEY_SKIP 0x20004U

enum {
    SV_DASHBOARD_JOYSTICK_HOLD_DELAY_MS = SV_DASHBOARD_NAV_HOLD_DELAY_MS,
    SV_DASHBOARD_JOYSTICK_HOLD_REPEAT_MS = SV_DASHBOARD_NAV_HOLD_REPEAT_MS,
};

typedef struct {
    bool active;
    bool scroll_mode;
    uint32_t physical_key;
    uint32_t next_repeat_at_ms;
    uint32_t scroll_last_at_ms;
    uint32_t scroll_remainder_ms;
    uint16_t repeat_count;
} sv_dashboard_joystick_hold_t;

void sv_dashboard_joystick_hold_start(sv_dashboard_joystick_hold_t *hold,
                                      uint32_t physical_key,
                                      uint32_t now_ms);
void sv_dashboard_joystick_hold_stop(sv_dashboard_joystick_hold_t *hold);
bool sv_dashboard_joystick_hold_take_repeat(sv_dashboard_joystick_hold_t *hold,
                                            uint32_t now_ms,
                                            uint32_t *physical_key);
bool sv_dashboard_joystick_hold_is_active(
    const sv_dashboard_joystick_hold_t *hold);
bool sv_dashboard_joystick_hold_matches(
    const sv_dashboard_joystick_hold_t *hold,
    uint32_t physical_key,
    bool scroll_mode);
void sv_dashboard_joystick_hold_start_scroll(
    sv_dashboard_joystick_hold_t *hold,
    uint32_t physical_key,
    uint32_t now_ms);
bool sv_dashboard_joystick_hold_is_scroll(
    const sv_dashboard_joystick_hold_t *hold);
bool sv_dashboard_joystick_hold_take_scroll_delta(
    sv_dashboard_joystick_hold_t *hold,
    uint32_t now_ms,
    uint32_t *delta_y);
