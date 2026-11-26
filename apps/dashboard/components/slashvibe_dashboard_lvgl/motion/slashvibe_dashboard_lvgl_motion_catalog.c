#include "slashvibe_dashboard_lvgl_motion_catalog.h"

#include <limits.h>

#include <stddef.h>

sv_dashboard_motion_budget_t sv_dashboard_motion_budget_begin(
    uint8_t periodic_limit,
    uint8_t animated_limit,
    uint8_t logical_limit,
    uint8_t one_shot_controller_count,
    uint8_t one_shot_animated_node_count)
{
    if(periodic_limit > SV_DASHBOARD_MOTION_MAX_PERIODIC_CONTROLLERS) {
        periodic_limit = SV_DASHBOARD_MOTION_MAX_PERIODIC_CONTROLLERS;
    }
    if(animated_limit > SV_DASHBOARD_MOTION_MAX_ANIMATED_NODES) {
        animated_limit = SV_DASHBOARD_MOTION_MAX_ANIMATED_NODES;
    }
    if(logical_limit > SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS) {
        logical_limit = SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS;
    }
    uint8_t logical_periodic_limit = logical_limit > one_shot_controller_count ?
        (uint8_t)(logical_limit - one_shot_controller_count) : 0U;
    if(periodic_limit > logical_periodic_limit) {
        periodic_limit = logical_periodic_limit;
    }
    animated_limit = animated_limit > one_shot_animated_node_count ?
        (uint8_t)(animated_limit - one_shot_animated_node_count) : 0U;
    return (sv_dashboard_motion_budget_t) {
        .periodic_remaining = periodic_limit,
        .animated_remaining = animated_limit,
    };
}

bool sv_dashboard_motion_budget_try_acquire(
    sv_dashboard_motion_budget_t *budget,
    uint8_t animated_node_count)
{
    if(budget == NULL || animated_node_count == 0U ||
       budget->periodic_remaining == 0U ||
       animated_node_count > budget->animated_remaining) {
        return false;
    }
    budget->periodic_remaining--;
    budget->animated_remaining = (uint8_t)(
        budget->animated_remaining - animated_node_count);
    budget->periodic_used++;
    budget->animated_used = (uint8_t)(
        budget->animated_used + animated_node_count);
    return true;
}

typedef struct {
    uint16_t x1;
    uint16_t y1;
    uint16_t x2;
    uint16_t y2;
} cubic_bezier_t;

static uint16_t q16_lerp(uint16_t from, uint16_t to, uint16_t progress)
{
    int32_t delta = (int32_t)to - from;
    int64_t scaled = (int64_t)delta * progress;
    if(scaled >= 0) scaled += 32767;
    else scaled -= 32767;
    int32_t value = (int32_t)from + (int32_t)(scaled / 65535);
    if(value < 0) return 0U;
    if(value > 65535) return 65535U;
    return (uint16_t)value;
}

static uint16_t cubic_component(uint16_t first,
                                uint16_t second,
                                uint16_t t)
{
    uint16_t a = q16_lerp(0U, first, t);
    uint16_t b = q16_lerp(first, second, t);
    uint16_t c = q16_lerp(second, 65535U, t);
    uint16_t d = q16_lerp(a, b, t);
    uint16_t e = q16_lerp(b, c, t);
    return q16_lerp(d, e, t);
}

static cubic_bezier_t easing_curve(sv_dashboard_motion_easing_t easing)
{
    switch(easing) {
    case SV_DASHBOARD_MOTION_EASE_OUT:
        return (cubic_bezier_t) {10486U, 65535U, 19661U, 65535U};
    case SV_DASHBOARD_MOTION_EASE_STANDARD:
        return (cubic_bezier_t) {13107U, 0U, 0U, 65535U};
    case SV_DASHBOARD_MOTION_EASE_IN_OUT:
        return (cubic_bezier_t) {42598U, 0U, 22937U, 65535U};
    case SV_DASHBOARD_MOTION_EASE_IN:
        return (cubic_bezier_t) {45875U, 0U, 55049U, 0U};
    case SV_DASHBOARD_MOTION_EASE_LINEAR:
    default:
        return (cubic_bezier_t) {0U, 0U, 65535U, 65535U};
    }
}

/* In WouoUI, the formula `current += (target-current)*gain` corresponds to an exponential progression.
 * Replace the frame-by-frame gain with a normalized time sampling. A change in the frame rate will not affect the speed; the end point has a finite range.
 * The decay time constant is half of the duration, and is normalized to the target at the end.
 * Only fixed-point tables and interpolation are used. P4/Simulator are shared, without introducing floating-point numbers or additional timers. */
static uint16_t follow_phase_q16(uint16_t progress)
{
    static const uint16_t samples[33] = {
        0U, 4592U, 8906U, 12958U, 16765U, 20341U, 23701U, 26857U,
        29822U, 32607U, 35224U, 37682U, 39991U, 42160U, 44197U, 46112U,
        47910U, 49599U, 51186U, 52677U, 54078U, 55393U, 56629U, 57790U,
        58881U, 59905U, 60868U, 61772U, 62622U, 63420U, 64169U, 64873U,
        65535U
    };
    uint32_t scaled = (uint32_t)progress * 32U;
    uint8_t index = (uint8_t)(scaled / UINT16_MAX);
    if(index >= 32U) return UINT16_MAX;
    return q16_lerp(samples[index], samples[index + 1U],
                    (uint16_t)(scaled % UINT16_MAX));
}

uint16_t sv_dashboard_motion_ease_q16(sv_dashboard_motion_easing_t easing,
                                      uint16_t progress_q16)
{
    if(easing == SV_DASHBOARD_MOTION_EASE_LINEAR || progress_q16 == 0U ||
       progress_q16 == 65535U) {
        return progress_q16;
    }

    if(easing == SV_DASHBOARD_MOTION_EASE_FOLLOW)
        return follow_phase_q16(progress_q16);
    cubic_bezier_t curve = easing_curve(easing);
    uint16_t low = 0U;
    uint16_t high = 65535U;
    for(uint8_t iteration = 0U; iteration < 16U; ++iteration) {
        uint16_t middle = (uint16_t)(low + ((uint32_t)high - low) / 2U);
        if(cubic_component(curve.x1, curve.x2, middle) < progress_q16) {
            low = (uint16_t)(middle + 1U);
        } else {
            high = middle;
        }
    }
    return cubic_component(curve.y1, curve.y2, high);
}

int32_t sv_dashboard_motion_lerp(int32_t from,
                                 int32_t to,
                                 uint16_t progress_q16)
{
    int64_t delta = (int64_t)to - from;
    int64_t scaled = delta * progress_q16;
    if(scaled >= 0) scaled += 32767;
    else scaled -= 32767;
    return from + (int32_t)(scaled / 65535);
}

uint32_t sv_dashboard_motion_lerp_rgb24(uint32_t from_rgb,
                                        uint32_t to_rgb,
                                        uint16_t progress_q16)
{
    uint32_t result = 0U;
    for(uint8_t shift = 0U; shift <= 16U; shift += 8U) {
        int32_t from = (int32_t)((from_rgb >> shift) & 0xFFU);
        int32_t to = (int32_t)((to_rgb >> shift) & 0xFFU);
        uint32_t channel = (uint32_t)sv_dashboard_motion_lerp(
            from, to, progress_q16);
        result |= (channel & 0xFFU) << shift;
    }
    return result;
}

uint16_t sv_dashboard_motion_quantize_phase(uint16_t progress_q16,
                                            uint8_t steps)
{
    if(progress_q16 == UINT16_MAX || steps == 0U) return progress_q16;

    uint32_t scaled = (uint32_t)progress_q16 * steps + UINT16_MAX / 2U;
    uint32_t bucket = scaled / UINT16_MAX;
    if(bucket >= steps) return UINT16_MAX;
    return (uint16_t)((bucket * UINT16_MAX) / steps);
}

void sv_dashboard_motion_track_set(sv_dashboard_motion_track_t *track,
                                   int32_t value)
{
    if(track == NULL) return;
    *track = (sv_dashboard_motion_track_t) {
        .from = value,
        .to = value,
        .last_sample_value = value,
        .sample_initialized = true,
    };
}

static int32_t clamp_velocity_for_delta(int32_t velocity_q16_per_ms,
                                         int32_t delta,
                                         uint32_t duration_ms)
{
    if(delta == 0 || duration_ms == 0U) return 0;
    int64_t distance = delta < 0 ? -(int64_t)delta : (int64_t)delta;
    int64_t limit = distance * 3LL * 65536LL / duration_ms;
    if(limit > INT32_MAX) limit = INT32_MAX;
    if(limit < 0) limit = 0;
    if(velocity_q16_per_ms > (int32_t)limit) return (int32_t)limit;
    if(velocity_q16_per_ms < -(int32_t)limit) return -(int32_t)limit;
    return velocity_q16_per_ms;
}

void sv_dashboard_motion_track_retarget(sv_dashboard_motion_track_t *track,
                                        int32_t current,
                                        int32_t target,
                                        uint32_t now_ms,
                                        uint32_t duration_ms,
                                        sv_dashboard_motion_easing_t easing,
                                        bool reduced_motion)
{
    if(track == NULL) return;
    if(track->active) {
        (void)sv_dashboard_motion_track_sample(track, now_ms);
    }
    if(duration_ms < 80U) duration_ms = 80U;
    int32_t delta = target - current;
    int32_t carried_velocity = track->velocity_q16_per_ms;
    bool velocity_matches_target = easing != SV_DASHBOARD_MOTION_EASE_FOLLOW &&
        delta != 0 && carried_velocity != 0 &&
        ((delta > 0 && carried_velocity > 0) ||
         (delta < 0 && carried_velocity < 0));
    track->from = current;
    track->to = target;
    track->started_ms = now_ms;
    track->duration_ms = duration_ms;
    track->easing = easing;
    track->start_velocity_q16_per_ms = velocity_matches_target ?
        clamp_velocity_for_delta(carried_velocity, delta, duration_ms) : 0;
    track->continuous_retarget = velocity_matches_target &&
        track->start_velocity_q16_per_ms != 0;
    track->active = !reduced_motion && duration_ms > 0U && current != target;
    if(!track->active) {
        track->from = target;
        track->start_velocity_q16_per_ms = 0;
        track->velocity_q16_per_ms = 0;
        track->continuous_retarget = false;
    }
    track->last_sample_value = track->from;
    track->last_sample_ms = now_ms;
    track->sample_initialized = true;
}

static uint32_t track_elapsed_ms(const sv_dashboard_motion_track_t *track,
                                 uint32_t now_ms)
{
    /* All motion durations are far below INT32_MAX. A negative signed delta
     * therefore means the caller sampled an older frame timestamp, not a real
     * tick wrap. Hold the first frame instead of treating unsigned underflow as
     * an already-completed animation. */
    int32_t delta = (int32_t)(now_ms - track->started_ms);
    return delta < 0 ? 0U : (uint32_t)delta;
}

static int32_t sample_continuous_track(const sv_dashboard_motion_track_t *track,
                                       uint32_t elapsed_ms)
{
    if(track == NULL || track->duration_ms == 0U) return 0;
    uint64_t t = ((uint64_t)elapsed_ms * 65536U) / track->duration_ms;
    if(t > 65536U) t = 65536U;
    uint64_t t2 = t * t;
    uint64_t t3 = t2 * t;
    /* Cubic Hermite: current value and carried velocity, zero final velocity. */
    int64_t h01 = (int64_t)(-2LL * t3 + 3LL * t2 * 65536LL) /
        (65536LL * 65536LL);
    int64_t h10 = (int64_t)(t3 - 2LL * t2 * 65536LL +
                             t * 65536ULL * 65536ULL) /
        (65536LL * 65536LL);
    int64_t distance = (int64_t)track->to - track->from;
    int64_t value = track->from +
        (distance * h01) / 65536LL +
        ((int64_t)track->start_velocity_q16_per_ms *
         (int64_t)track->duration_ms * h10) / (65536LL * 65536LL);
    int64_t low = track->from < track->to ? track->from : track->to;
    int64_t high = track->from > track->to ? track->from : track->to;
    if(value < low) value = low;
    if(value > high) value = high;
    return (int32_t)value;
}

int32_t sv_dashboard_motion_track_sample(sv_dashboard_motion_track_t *track,
                                         uint32_t now_ms)
{
    if(track == NULL) return 0;
    if(!track->active) return track->to;
    uint32_t elapsed = track_elapsed_ms(track, now_ms);
    if(elapsed >= track->duration_ms) {
        track->active = false;
        track->from = track->to;
        track->velocity_q16_per_ms = 0;
        track->start_velocity_q16_per_ms = 0;
        track->continuous_retarget = false;
        track->last_sample_value = track->to;
        track->last_sample_ms = now_ms;
        return track->to;
    }
    uint16_t linear = (uint16_t)(((uint64_t)elapsed * 65535U) /
                                 track->duration_ms);
    int32_t value = track->continuous_retarget ?
        sample_continuous_track(track, elapsed) :
        sv_dashboard_motion_lerp(
            track->from,
            track->to,
            sv_dashboard_motion_ease_q16(track->easing, linear));
    if(track->sample_initialized && now_ms != track->last_sample_ms) {
        uint32_t sample_delta_ms = now_ms - track->last_sample_ms;
        if(sample_delta_ms != 0U) {
            int64_t measured = ((int64_t)value - track->last_sample_value) *
                65536LL / sample_delta_ms;
            track->velocity_q16_per_ms = (int32_t)((
                (int64_t)track->velocity_q16_per_ms * 3LL + measured) / 4LL);
        }
    }
    track->last_sample_value = value;
    track->last_sample_ms = now_ms;
    track->sample_initialized = true;
    return value;
}

uint16_t sv_dashboard_motion_periodic_triangle_q16(uint32_t elapsed_ms,
                                                   uint32_t period_ms)
{
    if(period_ms == 0U) return 0U;
    uint32_t phase = elapsed_ms % period_ms;
    uint32_t half = period_ms / 2U;
    if(half == 0U) return 0U;
    if(phase <= half) {
        return (uint16_t)(((uint64_t)phase * 65535U) / half);
    }
    uint32_t reverse_span = period_ms - half;
    return (uint16_t)(((uint64_t)(period_ms - phase) * 65535U) /
                      reverse_span);
}

uint16_t sv_dashboard_motion_spring_q16(uint16_t progress_q16)
{
    /* Fixed samples of the frozen Figma spring (m=1, k=1034, c=60).
     * Linear interpolation keeps both host and P4 output bounded and avoids
     * floating-point drift or overshoot in the render path. */
    static const uint16_t samples[17] = {
        0U, 7038U, 20312U, 33390U, 43995U, 51763U, 57085U, 60549U,
        62711U, 64006U, 64753U, 65165U, 65381U, 65487U, 65534U,
        65535U, 65535U,
    };
    uint32_t scaled = (uint32_t)progress_q16 * 16U;
    uint8_t index = (uint8_t)(scaled / 65535U);
    if(index >= 16U) return 65535U;
    uint16_t local = (uint16_t)(scaled - (uint32_t)index * 65535U);
    return q16_lerp(samples[index], samples[index + 1U], local);
}

uint16_t sv_dashboard_motion_track_progress_q16(
    const sv_dashboard_motion_track_t *track,
    uint32_t now_ms)
{
    if(track == NULL || !track->active || track->duration_ms == 0U) {
        return 65535U;
    }
    uint32_t elapsed = track_elapsed_ms(track, now_ms);
    if(elapsed >= track->duration_ms) return 65535U;
    return (uint16_t)(((uint64_t)elapsed * 65535U) / track->duration_ms);
}
