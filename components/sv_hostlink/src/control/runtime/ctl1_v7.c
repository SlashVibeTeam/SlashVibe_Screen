#include "sdkconfig.h"
#include "ctl1_v7.h"

#if SV_CTL1_V7_TX
#include "hostlink/ctl1_worker.h"
#include "ctl1_mode.h"
#include "slashvibe_mic_control_runtime.h"
#include "usb_cdc_runtime.h"

#include <inttypes.h>
#include <stdio.h>

static bool current(uint32_t generation)
{
    sv_ctl1_ticket_t ticket;
    uint32_t deadline;
    return usb_cdc_runtime_connection_generation() == generation && sv_ctl1_mode_current() &&
           sv_ctl1_worker_ticket(&ticket, &deadline) && ticket.generation == generation;
}

static bool byte_field(sv_ctl1_value_t args, const char *name, uint8_t *value)
{
    uint32_t n;
    if (!sv_ctl1_json_uint(sv_ctl1_json_member(args, name), &n) || n > UINT8_MAX) {
        return false;
    }
    *value = (uint8_t)n;
    return true;
}

static bool parse_custom(sv_ctl1_value_t args, sv_ac710_haptic_custom_t *custom)
{
    return sv_ctl1_json_count(args) == 5 &&
           byte_field(args, "strength", &custom->strength) &&
           byte_field(args, "frequency_hz", &custom->frequency_hz) &&
           byte_field(args, "duration_ms", &custom->duration_ms) &&
           byte_field(args, "count", &custom->count) &&
           byte_field(args, "interval_ms", &custom->interval_ms) &&
           sv_ac710_haptic_custom_valid(custom);
}

static bool parse_arg(uint8_t action, bool mutation, sv_ctl1_value_t args, uint8_t *value)
{
    unsigned count = sv_ctl1_json_count(args);
    if (action == SV_AC710_AUX_GET_CURSOR) {
        return count == 1 && byte_field(args, "channel", value) &&
               (*value == SV_AC710_AUX_LED || *value == SV_AC710_AUX_IMU ||
                *value == SV_AC710_AUX_HAPTIC);
    }
    /* Both switch methods use 0x33. An empty set must never become a query. */
    if (action == SV_AC710_AUX_HAPTIC_ENABLE && !mutation) {
        *value = SV_AC710_AUX_HAPTIC_QUERY;
        return count == 0;
    }
    if (action == SV_AC710_AUX_LED_SET || action == SV_AC710_AUX_HAPTIC_ENABLE) {
        bool enabled;
        if (count != 1 || !sv_ctl1_json_bool(sv_ctl1_json_member(args, "enabled"), &enabled)) {
            return false;
        }
        *value = enabled;
        return true;
    }
    if (action == SV_MIC_V7_INACTIVITY_SET || action == SV_AC710_AUX_HAPTIC_PLAY) {
        bool play = action == SV_AC710_AUX_HAPTIC_PLAY;
        return count == 1 && byte_field(args, play ? "effect" : "minutes", value) &&
               (!play || sv_ac710_aux_valid(SV_AC710_AUX_HAPTIC, action, *value));
    }
    return count == 0;
}

static const char *device_error(uint8_t error)
{
    switch (error) {
    case 1:
    case SV_AC710_AUX_INVALID: return "invalid_argument";
    case 2: return "apply_failed";
    case 3: return "persist_failed";
    case SV_AC710_AUX_UNSUPPORTED: return "unsupported_method";
    case SV_AC710_AUX_BUSY: return "busy";
    case SV_AC710_AUX_HARDWARE: return "device_failed";
    case SV_AC710_AUX_STALE: return "stale_transaction";
    case SV_AC710_AUX_DISABLED: return "haptic_disabled";
    default: return "invalid_response";
    }
}

static const char *execute(uint8_t action, bool mutation, sv_ctl1_value_t args,
                           char *out, size_t size)
{
    uint8_t arg = 0;
    sv_ac710_haptic_custom_t custom;
    const bool custom_play = action == SV_AC710_AUX_HAPTIC_PLAY_CUSTOM;
    const bool valid = custom_play ? parse_custom(args, &custom)
                                   : parse_arg(action, mutation, args, &arg);
    if (!valid) {
        return "invalid_argument";
    }
    sv_ctl1_ticket_t ticket;
    uint32_t deadline;
    if (!sv_ctl1_worker_ticket(&ticket, &deadline)) {
        return "unavailable";
    }
    const slashvibe_mic_exchange_context_t exchange = {
        .deadline_ms = deadline,
        .connection_generation = ticket.generation,
        .is_current = current,
    };
    const char *error = sv_ctl1_mode_prepare(action, &exchange);
    if (error) {
        return error;
    }
    bool issued = false;
    sv_mic_v7_reply_t reply;
    esp_err_t result = custom_play
        ? sv_mic_v7_play_custom(&custom, &exchange, &reply, &issued)
        : sv_mic_v7_exchange(action, arg, &exchange, &reply, &issued);
    if (result != ESP_OK) {
        if (mutation && issued) {
            return "outcome_unknown";
        }
        if (result == ESP_ERR_TIMEOUT) {
            return "timeout";
        }
        return result == ESP_ERR_INVALID_STATE ? "busy" : "unavailable";
    }
    if (reply.error) {
        return device_error(reply.error);
    }
    sv_ctl1_mode_finish(action, arg, reply.value);

    int n;
    switch (action) {
    case SV_AC710_AUX_GET_CURSOR:
        n = snprintf(out, size, "{\"channel\":%u,\"cursor\":%u}",
                     (unsigned)arg, (unsigned)reply.value);
        break;
    case SV_MIC_V7_BATTERY:
        if (reply.value == UINT8_MAX) {
            n = snprintf(out, size, "{\"valid\":false,\"flags\":%u}", (unsigned)reply.flags);
        } else {
            n = snprintf(out, size, "{\"valid\":true,\"percent\":%u,\"flags\":%u}",
                         (unsigned)reply.value, (unsigned)reply.flags);
        }
        break;
    case SV_MIC_V7_PING:
        n = snprintf(out, size, "{\"token\":%u}", (unsigned)reply.transaction);
        break;
    case SV_MIC_V7_VOLTAGE:
        if (reply.value == UINT16_MAX) {
            n = snprintf(out, size, "{\"valid\":false}");
        } else {
            n = snprintf(out, size, "{\"valid\":true,\"voltage_mv\":%u}", (unsigned)reply.value);
        }
        break;
    case SV_MIC_V7_INACTIVITY_GET:
    case SV_MIC_V7_INACTIVITY_SET:
        n = snprintf(out, size, "{\"minutes\":%u}", (unsigned)reply.value);
        break;
    case SV_AC710_AUX_LED_GET:
    case SV_AC710_AUX_LED_SET:
    case SV_AC710_AUX_HAPTIC_ENABLE:
        n = snprintf(out, size, "{\"enabled\":%s}", reply.value == 0x11 ? "true" : "false");
        break;
    default:
        /* Preserve the peer's distinct accepted, running and final results. */
        n = snprintf(out, size, "{\"result\":%u}", (unsigned)reply.value);
        break;
    }
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

/* These queries leave IMU state intact. Unknown methods block event delivery by default. */
static bool concurrent_query(sv_ctl1_method_fn handle)
{
    return handle == sv_ctl1_tx_cursor || handle == sv_ctl1_tx_ping ||
           handle == sv_ctl1_tx_battery_refresh || handle == sv_ctl1_tx_voltage ||
           handle == sv_ctl1_tx_haptic || handle == sv_ctl1_tx_haptic_enabled ||
           handle == sv_ctl1_tx_inactivity || handle == sv_ctl1_tx_led;
}

bool sv_ctl1_tx_is_query(sv_ctl1_method_fn handle)
{
    return concurrent_query(handle) || handle == sv_ctl1_tx_calibration ||
           handle == sv_ctl1_tx_stream;
}

#define TX_HANDLER(name, action) \
    const char *sv_ctl1_tx_##name(const sv_ctl1_device_t *device, sv_ctl1_value_t args, \
                                  char *out, size_t size) \
    { \
        (void)device; \
        return execute(action, !sv_ctl1_tx_is_query(sv_ctl1_tx_##name), args, out, size); \
    }

TX_HANDLER(cursor, SV_AC710_AUX_GET_CURSOR)
TX_HANDLER(battery_refresh, SV_MIC_V7_BATTERY)
TX_HANDLER(ping, SV_MIC_V7_PING)
TX_HANDLER(haptic, SV_AC710_AUX_HAPTIC_GET_STATE)
TX_HANDLER(haptic_enabled, SV_AC710_AUX_HAPTIC_ENABLE)
TX_HANDLER(calibration, SV_AC710_AUX_IMU_GET_CALIBRATION)
TX_HANDLER(stream, SV_AC710_AUX_IMU_GET_STREAM)
TX_HANDLER(inactivity, SV_MIC_V7_INACTIVITY_GET)
TX_HANDLER(led, SV_AC710_AUX_LED_GET)
TX_HANDLER(voltage, SV_MIC_V7_VOLTAGE)
TX_HANDLER(play, SV_AC710_AUX_HAPTIC_PLAY)
TX_HANDLER(play_custom, SV_AC710_AUX_HAPTIC_PLAY_CUSTOM)
TX_HANDLER(haptic_set, SV_AC710_AUX_HAPTIC_ENABLE)
TX_HANDLER(stop, SV_AC710_AUX_HAPTIC_STOP)
TX_HANDLER(cancel, SV_AC710_AUX_IMU_CANCEL_CALIBRATION)
TX_HANDLER(recalibrate, SV_AC710_AUX_IMU_RECALIBRATE)
TX_HANDLER(calibrate, SV_AC710_AUX_IMU_START_CALIBRATION)
TX_HANDLER(close, SV_AC710_AUX_IMU_CLOSE_STREAM)
TX_HANDLER(open, SV_AC710_AUX_IMU_OPEN_STREAM)
TX_HANDLER(inactivity_set, SV_MIC_V7_INACTIVITY_SET)
TX_HANDLER(led_set, SV_AC710_AUX_LED_SET)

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

const char *sv_ctl1_tx_sample(const sv_ctl1_device_t *device, sv_ctl1_value_t args,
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
    if (sv_ctl1_mode_imu_blocked() ||
        (sample.streaming && sample.stream_generation != usb_cdc_runtime_connection_generation())) {
        sample.stamp.freshness = SV_MIC_NO_SAMPLE;
    }
    return sample_json(&sample, out, size);
}

static bool allows_imu_event(sv_ctl1_method_fn handle)
{
    return concurrent_query(handle) || handle == sv_ctl1_tx_play ||
           handle == sv_ctl1_tx_play_custom || handle == sv_ctl1_tx_stop;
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

void sv_ctl1_poll_imu(sv_ctl1_imu_events_t *events, sv_ctl1_stream_t *stream)
{
    enum { MAX_AGE_MS = 40, STALL_MS = 60 };
    static const uint8_t backoff_ms[] = {2, 5, 10};
    if (!stream->session.ready || stream->count || stream->quarantined ||
        stream->generation != stream->transport->generation() || sv_ctl1_mode_imu_blocked()) {
        return;
    }
    sv_ctl1_method_fn handle = stream->session.worker_handle;
    if (stream->session.worker && !allows_imu_event(handle)) {
        if (events->sent) {
            ++events->worker_deferred;
        }
        return;
    }
    uint32_t now = stream->transport->now_ms();
    sv_mic_imu_snapshot_t sample;
    if (sv_mic_imu_read(&sample) != ESP_OK || !sample.streaming ||
        sample.stream_generation != stream->generation ||
        sample.stamp.freshness == SV_MIC_NO_SAMPLE) {
        return;
    }

    /* Keep the first sample of a new capture eligible for delivery. */
    bind_imu(events, &sample, sample.received - 1u);
    uint32_t pending = sample.received - events->processed;
    if (!pending) {
        return;
    }
    if (events->backing_off && (int32_t)(events->retry_ms - now) > 0) {
        usb_cdc_runtime_limit_poll_wait(events->retry_ms - now);
        return;
    }

    bool resume = events->backing_off;
    events->backing_off = false;

    /* Count pending records before looking at the two physical slots.
     * A long UART batch can give even old samples a recent decode time. */
    bool previous = pending == 2 && events->sent && !resume &&
                    now - events->last_sent_ms < STALL_MS && sample.has_previous &&
                    sample.previous_age_ms <= MAX_AGE_MS;
    if (previous) {
        sample.axes = sample.previous;
        sample.stamp.age_ms = sample.previous_age_ms;
        --sample.received;
    } else if (pending > 1) {
        events->skipped += pending - 1u;
        events->processed = sample.received - 1u;
        events->retries = 0;
    }
    /* Recheck freshness after encoding. Only BUSY with zero bytes written permits a retry. */
    char body[224];
    bool expired = sample.stamp.freshness != SV_MIC_FRESH || sample.stamp.age_ms > MAX_AGE_MS;
    sv_ctl1_tx_result_t tx = SV_CTL1_TX_FAILED;
    if (!expired && !sample_json(&sample, body, sizeof(body)) && !sv_ctl1_mode_imu_blocked() &&
        sample.source == sv_mic_v7_source_generation()) {
        expired = stream->transport->now_ms() - now > MAX_AGE_MS - sample.stamp.age_ms;
        if (!expired) {
            tx = sv_ctl1_stream_emit_event(stream, "TX", SV_CTL1_IMU_EVENT, body, handle);
        }
    }
    if (expired) {
        ++events->expired;
    } else if (tx == SV_CTL1_TX_BUSY) {
        ++events->usb_busy;
        if (previous) {
            /* Retire the predecessor, without charging the newer sample
             * for a write it has not attempted yet. */
            ++events->skipped;
            events->processed = sample.received;
        }
        if (events->retries < sizeof(backoff_ms)) {
            uint32_t delay = backoff_ms[events->retries];
            if (!previous) {
                ++events->retries;
            }
            events->backing_off = true;
            events->retry_ms = stream->transport->now_ms() + delay;
            usb_cdc_runtime_limit_poll_wait(delay);
            return;
        }
        ++events->exhausted;
    } else if (tx == SV_CTL1_TX_SENT) {
        if (events->sent) {
            events->coalesced += sample.received - events->received - 1u;
            uint32_t interval = now - events->last_sent_ms;
            if (interval > events->max_interval_ms) {
                events->max_interval_ms = interval;
            }
        }
        ++events->published;
        events->recovered += previous;
        events->sent = true;
        events->received = sample.received;
        events->last_sent_ms = now;
    } else {
        ++events->failed;
    }
    events->processed = sample.received;
    events->retries = 0;
    if (previous && tx == SV_CTL1_TX_SENT) {
        usb_cdc_runtime_limit_poll_wait(1);
    }
}
#endif
