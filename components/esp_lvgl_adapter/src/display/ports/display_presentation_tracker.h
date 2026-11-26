#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t submitted;
    uint64_t completed;
    uint64_t frame_epoch;
    uint64_t target_frame_epoch;
} display_presentation_tracker_t;

/*
 * Continuous-refresh callbacks do not identify the framebuffer they completed.
 * The bridge therefore chooses the number of post-submit frame events required
 * for its mode and records the target epoch alongside the submission sequence.
 */
static inline uint64_t display_presentation_tracker_submit(
    display_presentation_tracker_t *tracker,
    uint8_t required_frame_events)
{
    if(required_frame_events == 0U) required_frame_events = 1U;
    tracker->submitted++;
    tracker->target_frame_epoch =
        tracker->frame_epoch + required_frame_events;
    return tracker->submitted;
}

static inline __attribute__((always_inline)) bool display_presentation_tracker_has_pending(
    const display_presentation_tracker_t *tracker)
{
    return tracker->completed < tracker->submitted;
}

static inline __attribute__((always_inline)) bool display_presentation_tracker_observe_frame_event(
    display_presentation_tracker_t *tracker)
{
    tracker->frame_epoch++;
    if(!display_presentation_tracker_has_pending(tracker) ||
       tracker->frame_epoch < tracker->target_frame_epoch) {
        return false;
    }
    tracker->completed = tracker->submitted;
    return true;
}

static inline bool display_presentation_tracker_submitted_after(
    const display_presentation_tracker_t *tracker,
    uint64_t fence)
{
    return tracker->submitted > fence;
}

static inline bool display_presentation_tracker_reached(
    const display_presentation_tracker_t *tracker,
    uint64_t target)
{
    return tracker->completed >= target;
}
