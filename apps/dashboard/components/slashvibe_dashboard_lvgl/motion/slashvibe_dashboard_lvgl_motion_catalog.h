#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    SV_DASHBOARD_MOTION_PRESS_MS = 90,
    SV_DASHBOARD_MOTION_FAST_MS = 140,
    SV_DASHBOARD_MOTION_STATE_MS = 180,
    /* Row typography and color settle promptly; the full-width outline uses
     * its own physical transfer duration below. */
    SV_DASHBOARD_MOTION_FOCUS_MS = 240,
    /* The longest convergence time for the box/scroll target follow-up; the new target continues immediately, without waiting for this timeout.
     * The curve alignment and list displacement are normalized at the same time, to avoid reverse jumping at the window edges. */
    SV_DASHBOARD_MOTION_SELECTION_TRANSFER_MS = 160,
    /* The projection of the host's rearrangement retains the original rhythm, independent of the duration of the user switching sessions. */
    SV_DASHBOARD_MOTION_ROW_REORDER_MS = 320,
    SV_DASHBOARD_MOTION_CONTENT_MS = 220,
    SV_DASHBOARD_MOTION_WAITING_SELECTION_MS = 220,
    SV_DASHBOARD_MOTION_WAITING_CONFIRM_MS = 80,
    SV_DASHBOARD_MOTION_WAITING_EXIT_MS = 120,
    SV_DASHBOARD_MOTION_WAITING_ENTER_MS = 140,
    SV_DASHBOARD_MOTION_WAITING_TRANSLATION_PX = 24,
    SV_DASHBOARD_MOTION_NUMERIC_ROLL_MS = 170,
    SV_DASHBOARD_MOTION_NUMERIC_STAGGER_MS = 20,
    SV_DASHBOARD_MOTION_NUMERIC_COLOR_MS = 180,
    SV_DASHBOARD_MOTION_NUMERIC_SLOP_PX = 2,
    SV_DASHBOARD_MOTION_NUMERIC_CHANGED_SLOTS_MAX = 4,
    SV_DASHBOARD_MOTION_SCROLL_MS = 220,
    SV_DASHBOARD_MOTION_DETAIL_STEP_MS = 100,
    /* List/Detail uses one normalized retained-page timeline.  Individual
     * layers derive their delayed phases from this clock instead of owning
     * independent LVGL animations/controllers. */
    SV_DASHBOARD_MOTION_DETAIL_ENTER_MS = 400,
    SV_DASHBOARD_MOTION_DETAIL_EXIT_MS = 410,
    SV_DASHBOARD_MOTION_PAGE_MS = 240,
    SV_DASHBOARD_MOTION_PAGE_CONTENT_MS = 300,
    SV_DASHBOARD_MOTION_PAGE_BUMP_MS = 220,
    SV_DASHBOARD_MOTION_PAGE_LEAD_MS = 110,
    SV_DASHBOARD_MOTION_PAGE_HEADER_MS = 250,
    SV_DASHBOARD_MOTION_PAGE_DETAIL_TITLE_DELAY_MS = 40,
    SV_DASHBOARD_MOTION_PAGE_DETAIL_BODY_DELAY_MS = 80,
    SV_DASHBOARD_MOTION_PAGE_DETAIL_BODY_STAGGER_MS = 55,
    SV_DASHBOARD_MOTION_PAGE_DETAIL_BODY_GROUPS = 3,
    SV_DASHBOARD_MOTION_PAGE_TIMELINE_MS =
        SV_DASHBOARD_MOTION_PAGE_LEAD_MS +
        SV_DASHBOARD_MOTION_PAGE_DETAIL_BODY_DELAY_MS +
        (SV_DASHBOARD_MOTION_PAGE_DETAIL_BODY_GROUPS - 1) *
            SV_DASHBOARD_MOTION_PAGE_DETAIL_BODY_STAGGER_MS +
        SV_DASHBOARD_MOTION_PAGE_CONTENT_MS,
    SV_DASHBOARD_MOTION_PAGE_LIST_TRANSLATION_PX = 80,
    SV_DASHBOARD_MOTION_ERROR_HOLD_MS = 600,
    /* Host focus hint: the scrollbar shrinks to the frame position, then
     * grows left into the focus frame. Exit plays the reverse. */
    SV_DASHBOARD_MOTION_HOST_FOCUS_ENTER_MS = 360,
    SV_DASHBOARD_MOTION_HOST_FOCUS_EXIT_MS = 260,
    SV_DASHBOARD_MOTION_INPUT_COALESCE_MS = 80,
    SV_DASHBOARD_MOTION_STREAM_COALESCE_MS = 100,
    SV_DASHBOARD_MOTION_ACTIVITY_DOTS_PERIOD_MS = 900,
    SV_DASHBOARD_MOTION_ACTIVITY_DOTS_STEP_MS = 225,
    SV_DASHBOARD_MOTION_PROGRESS_SPINNER_PERIOD_MS = 1000,
    SV_DASHBOARD_MOTION_MAX_TRANSLATION_PX = 16,
    SV_DASHBOARD_MOTION_MAX_PAGE_TRANSLATION_PX = 32,
    SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS = 4,
    SV_DASHBOARD_MOTION_MAX_PERIODIC_CONTROLLERS = 2,
    SV_DASHBOARD_MOTION_MAX_ANIMATED_NODES = 8,
    SV_DASHBOARD_PAGE_TRANSITION_LOGICAL_CONTROLLERS = 1,
    SV_DASHBOARD_PAGE_TRANSITION_ANIMATED_NODES = 2,
    SV_DASHBOARD_PAGE_CHOREOGRAPHY_ANIMATED_NODES = 8,
    /* RGB565 cannot represent every q16 color sample. Geometry and text
     * opacity still consume the full controller phase. */
    SV_DASHBOARD_MOTION_RGB565_COLOR_STEPS = 8,
};

typedef enum {
    SV_DASHBOARD_MOTION_EASE_LINEAR = 0,
    SV_DASHBOARD_MOTION_EASE_OUT,
    SV_DASHBOARD_MOTION_EASE_STANDARD,
    SV_DASHBOARD_MOTION_EASE_IN_OUT,
    SV_DASHBOARD_MOTION_EASE_IN,
    /* WouoUI-style target following: Decreases based on the remaining distance. Input for redirection does not inherit the old speed. */
    SV_DASHBOARD_MOTION_EASE_FOLLOW,
} sv_dashboard_motion_easing_t;

typedef struct {
    int32_t from;
    int32_t to;
    uint32_t started_ms;
    uint32_t duration_ms;
    sv_dashboard_motion_easing_t easing;
    int32_t start_velocity_q16_per_ms;
    int32_t velocity_q16_per_ms;
    int32_t last_sample_value;
    uint32_t last_sample_ms;
    bool sample_initialized;
    bool continuous_retarget;
    bool active;
} sv_dashboard_motion_track_t;

typedef struct {
    uint8_t periodic_remaining;
    uint8_t animated_remaining;
    uint8_t periodic_used;
    uint8_t animated_used;
} sv_dashboard_motion_budget_t;

sv_dashboard_motion_budget_t sv_dashboard_motion_budget_begin(
    uint8_t periodic_limit,
    uint8_t animated_limit,
    uint8_t logical_limit,
    uint8_t one_shot_controller_count,
    uint8_t one_shot_animated_node_count);
bool sv_dashboard_motion_budget_try_acquire(
    sv_dashboard_motion_budget_t *budget,
    uint8_t animated_node_count);

uint16_t sv_dashboard_motion_ease_q16(sv_dashboard_motion_easing_t easing,
                                      uint16_t progress_q16);
int32_t sv_dashboard_motion_lerp(int32_t from,
                                 int32_t to,
                                 uint16_t progress_q16);
uint32_t sv_dashboard_motion_lerp_rgb24(uint32_t from_rgb,
                                        uint32_t to_rgb,
                                        uint16_t progress_q16);
uint16_t sv_dashboard_motion_quantize_phase(uint16_t progress_q16,
                                            uint8_t steps);
void sv_dashboard_motion_track_set(sv_dashboard_motion_track_t *track,
                                   int32_t value);
void sv_dashboard_motion_track_retarget(sv_dashboard_motion_track_t *track,
                                        int32_t current,
                                        int32_t target,
                                        uint32_t now_ms,
                                        uint32_t duration_ms,
                                        sv_dashboard_motion_easing_t easing,
                                        bool reduced_motion);
int32_t sv_dashboard_motion_track_sample(sv_dashboard_motion_track_t *track,
                                         uint32_t now_ms);
uint16_t sv_dashboard_motion_periodic_triangle_q16(uint32_t elapsed_ms,
                                                   uint32_t period_ms);
uint16_t sv_dashboard_motion_spring_q16(uint16_t progress_q16);
uint16_t sv_dashboard_motion_track_progress_q16(
    const sv_dashboard_motion_track_t *track,
    uint32_t now_ms);
