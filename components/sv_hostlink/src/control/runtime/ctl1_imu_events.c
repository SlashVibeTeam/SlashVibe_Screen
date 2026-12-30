#include "sdkconfig.h"
#include "ctl1_imu_events.h"
#include "ctl1_tx_commands.h"

#if SV_CTL1_TX_CONTROL_ENABLED
#include "ctl1_streaming_session.h"
#include "slashvibe_mic_control_runtime.h"
#include "usb_cdc_runtime.h"

#include <inttypes.h>
#include <stdio.h>

static const char *sample_json(const sv_mic_imu_snapshot_t *sample, char *out, size_t size)
{
    const sv_ac710_imu_sample_t *a = &sample->axes;
    int n;
    if (sample->stamp.freshness == SV_MIC_NO_SAMPLE) {
        n = snprintf(out, size, "{\"freshness\":\"no_sample\"}");
    } else {
        n = snprintf(out, size, "{\"freshness\":\"%s\",\"age_ms\":%" PRIu32
            ",\"sample_sequence\":%u,\"received\":%" PRIu32 ",\"gaps\":%" PRIu32
            ",\"ax\":%d,\"ay\":%d,\"az\":%d,\"gx\":%d,\"gy\":%d,\"gz\":%d}",
            sample->stamp.freshness == SV_MIC_FRESH ? "fresh" : "stale",
            sample->stamp.age_ms, (unsigned)a->sequence, sample->received, sample->gaps,
            a->ax, a->ay, a->az, a->gx, a->gy, a->gz);
    }
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

const char *sv_ctl1_imu_sample_read(const sv_ctl1_device_t *device, sv_ctl1_value_t args,
                                     char *out, size_t size)
{
    (void)device;
    if (sv_ctl1_json_count(args)) {
        return "invalid_argument";
    }
    sv_mic_imu_snapshot_t sample;
    if (sv_mic_imu_read(&sample) != ESP_OK) {
        return "unavailable";
    }
    /* A status query may recover the TX snapshot without granting CDC events.
     * A snapshot still owned by an earlier CDC stream must not cross bindings. */
    if (sv_ctl1_streaming_imu_blocked() ||
        (sample.streaming && sample.stream_generation != usb_cdc_runtime_connection_generation())) {
        sample.stamp.freshness = SV_MIC_NO_SAMPLE;
    }
    return sample_json(&sample, out, size);
}

/* Keep diagnostics for the CDC connection. Reset the cursor and retries for each capture. */
static void bind_imu(sv_ctl1_imu_events_t *events, const sv_mic_imu_snapshot_t *sample,
                     uint32_t processed)
{
    if (events->bound && events->epoch == sample->stamp.epoch &&
        events->source == sample->source && events->series == sample->series) {
        return;
    }
    events->bound = true;
    events->epoch = sample->stamp.epoch;
    events->source = sample->source;
    events->series = sample->series;
    events->sent = false;
    events->processed = processed;
    events->retries = 0;
    events->backing_off = false;
}

void sv_ctl1_imu_opened(sv_ctl1_imu_events_t *events, uint32_t generation)
{
    sv_mic_imu_snapshot_t sample;
    if (sv_mic_imu_read(&sample) == ESP_OK && sample.streaming &&
        sample.stream_generation == generation) {
        bind_imu(events, &sample, sample.received);
    }
}

enum { IMU_MAX_AGE_MS = 40 };
typedef enum { IMU_WAIT, IMU_LATEST, IMU_PREVIOUS } imu_choice_t;

static bool can_publish_imu(sv_ctl1_imu_events_t *events, const sv_ctl1_stream_t *stream)
{
    if (!stream->session.ready || stream->count || stream->quarantined ||
        stream->generation != stream->transport->generation() || sv_ctl1_streaming_imu_blocked()) {
        return false;
    }
    if (stream->session.worker && !sv_ctl1_tx_allows_imu_events(stream->session.worker_handle)) {
        if (events->sent) {
            ++events->worker_deferred;
        }
        return false;
    }
    return true;
}

static imu_choice_t select_imu_sample(sv_ctl1_imu_events_t *events,
                                      sv_mic_imu_snapshot_t *sample, uint32_t now)
{
    enum { STALL_MS = 60 };
    /* Keep the first sample of a new capture eligible for delivery. */
    bind_imu(events, sample, sample->received - 1u);
    uint32_t pending = sample->received - events->processed;
    if (!pending) {
        return IMU_WAIT;
    }
    if (events->backing_off && (int32_t)(events->retry_ms - now) > 0) {
        usb_cdc_runtime_limit_poll_wait(events->retry_ms - now);
        return IMU_WAIT;
    }

    bool resume = events->backing_off;
    events->backing_off = false;

    /* Check the backlog first. UART can decode several old samples at nearly the same time. */
    bool previous = pending == 2 && events->sent && !resume &&
                    now - events->last_sent_ms < STALL_MS && sample->has_previous &&
                    sample->previous_age_ms <= IMU_MAX_AGE_MS;
    if (previous) {
        sample->axes = sample->previous;
        sample->stamp.age_ms = sample->previous_age_ms;
        --sample->received;
    } else if (pending > 1) {
        events->skipped += pending - 1u;
        events->processed = sample->received - 1u;
        events->retries = 0;
    }
    return previous ? IMU_PREVIOUS : IMU_LATEST;
}

static bool defer_busy_imu(sv_ctl1_imu_events_t *events, const sv_ctl1_transport_t *transport,
                           uint32_t received, bool previous)
{
    static const uint8_t backoff_ms[] = {2, 5, 10};
    ++events->usb_busy;
    if (previous) {
        /* Drop the predecessor without spending the newest sample's retry budget. */
        ++events->skipped;
        events->processed = received;
    }
    if (events->retries >= sizeof(backoff_ms)) {
        ++events->exhausted;
        return false;
    }
    uint32_t delay = backoff_ms[events->retries];
    if (!previous) {
        ++events->retries;
    }
    events->backing_off = true;
    events->retry_ms = transport->now_ms() + delay;
    usb_cdc_runtime_limit_poll_wait(delay);
    return true;
}

static void deliver_imu(sv_ctl1_imu_events_t *events, sv_ctl1_stream_t *stream,
                        const sv_mic_imu_snapshot_t *sample, uint32_t now, bool previous)
{
    /* Recheck freshness after encoding. Only BUSY with zero bytes written permits a retry. */
    char body[224];
    bool expired = sample->stamp.freshness != SV_MIC_FRESH ||
                   sample->stamp.age_ms > IMU_MAX_AGE_MS;
    sv_ctl1_tx_result_t tx = SV_CTL1_TX_FAILED;
    if (!expired && !sample_json(sample, body, sizeof(body)) && !sv_ctl1_streaming_imu_blocked() &&
        sample->source == sv_mic_tx_source_generation()) {
        expired = stream->transport->now_ms() - now > IMU_MAX_AGE_MS - sample->stamp.age_ms;
        if (!expired) {
            tx = sv_ctl1_stream_emit_event(stream, "TX", SV_CTL1_IMU_EVENT, body,
                                           stream->session.worker_handle);
        }
    }
    if (expired) {
        ++events->expired;
    } else if (tx == SV_CTL1_TX_BUSY) {
        if (defer_busy_imu(events, stream->transport, sample->received, previous)) {
            return;
        }
    } else if (tx == SV_CTL1_TX_SENT) {
        if (events->sent) {
            events->coalesced += sample->received - events->received - 1u;
            uint32_t interval = now - events->last_sent_ms;
            if (interval > events->max_interval_ms) {
                events->max_interval_ms = interval;
            }
        }
        ++events->published;
        events->recovered += previous;
        events->sent = true;
        events->received = sample->received;
        events->last_sent_ms = now;
        if (previous) {
            usb_cdc_runtime_limit_poll_wait(1);
        }
    } else {
        ++events->failed;
    }
    events->processed = sample->received;
    events->retries = 0;
}

void sv_ctl1_poll_imu(sv_ctl1_imu_events_t *events, sv_ctl1_stream_t *stream)
{
    if (!can_publish_imu(events, stream)) {
        return;
    }
    uint32_t now = stream->transport->now_ms();
    sv_mic_imu_snapshot_t sample;
    if (sv_mic_imu_read(&sample) != ESP_OK || !sample.streaming ||
        sample.stream_generation != stream->generation ||
        sample.stamp.freshness == SV_MIC_NO_SAMPLE) {
        return;
    }

    imu_choice_t choice = select_imu_sample(events, &sample, now);
    if (choice != IMU_WAIT) {
        deliver_imu(events, stream, &sample, now, choice == IMU_PREVIOUS);
    }
}
#endif
