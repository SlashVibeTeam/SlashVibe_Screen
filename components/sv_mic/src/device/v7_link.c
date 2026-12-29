#include "v7_link.h"
#include "slashvibe_mic_control_protocol.h"

enum { SAMPLE_FRESH_MS = 100, REBASE_MS = 500, SIMPLE_TIMEOUT_MS = 750 };

void sv_mic_v7_reset(sv_mic_v7_link_t *link)
{
    sv_ac710_aux_reset(&link->aux);
    link->channel = 0;
    link->done = false;
    link->stream_closed = false;
    link->sample = (sv_mic_imu_snapshot_t){0};
}

void sv_mic_v7_note_ota(sv_mic_v7_link_t *link, uint8_t opcode)
{
    /* RX OTA queries briefly use UART. Only BEGIN suspends radio traffic. */
    if (opcode == 1u) {
        sv_mic_v7_reset(link);
    }
}

static uint8_t next_token(uint8_t token)
{
    return token == UINT8_MAX ? 1u : token + 1u;
}

bool sv_mic_v7_background_query(sv_mic_v7_link_t *link, uint8_t payload[4])
{
    if (link->channel) {
        return false;
    }
    /* Share the sequence space so a late poll cannot satisfy a foreground refresh. */
    link->token = next_token(link->token);
    slashvibe_ac710_power_query(link->token, payload);
    return true;
}

static bool begin(sv_mic_v7_link_t *link, uint8_t action, uint8_t arg, uint32_t generation,
                  const sv_ac710_haptic_custom_t *custom)
{
    if (!link || link->channel) {
        return false;
    }
    uint8_t channel;
    if (action == SV_AC710_AUX_HAPTIC_PLAY_CUSTOM) {
        channel = SV_AC710_AUX_HAPTIC;
        if (!sv_ac710_aux_begin_custom(&link->aux, custom)) {
            return false;
        }
    } else if (action == SV_MIC_V7_PING) {
        if (arg) {
            return false;
        }
        channel = SLASHVIBE_MIC_UART_CHANNEL_CONTROL;
    } else if (action == SV_MIC_V7_BATTERY || action == SV_MIC_V7_VOLTAGE ||
               action == SV_MIC_V7_INACTIVITY_GET ||
               action == SV_MIC_V7_INACTIVITY_SET) {
        if (action != SV_MIC_V7_INACTIVITY_SET && arg) {
            return false;
        }
        channel = SLASHVIBE_MIC_UART_CHANNEL_POWER;
    } else if (action == SV_AC710_AUX_GET_CURSOR) {
        channel = arg;
        if (!sv_ac710_aux_cursor_begin(&link->aux, channel)) {
            return false;
        }
    } else {
        if (action == SV_AC710_AUX_LED_GET || action == SV_AC710_AUX_LED_SET) {
            channel = SV_AC710_AUX_LED;
        } else if (action >= SV_AC710_AUX_IMU_GET_STREAM &&
                   action <= SV_AC710_AUX_IMU_GET_CALIBRATION) {
            channel = SV_AC710_AUX_IMU;
        } else {
            channel = SV_AC710_AUX_HAPTIC;
        }
        if (!sv_ac710_aux_begin(&link->aux, channel, action, arg)) {
            return false;
        }
    }
    link->generation = generation;
    link->action = action;
    link->channel = channel;
    link->arg = arg;
    link->sent = false;
    link->done = false;
    return true;
}

bool sv_mic_v7_begin(sv_mic_v7_link_t *link, uint8_t action, uint8_t arg, uint32_t generation)
{
    return begin(link, action, arg, generation, NULL);
}

bool sv_mic_v7_begin_custom(sv_mic_v7_link_t *link, const sv_ac710_haptic_custom_t *custom,
                            uint32_t generation)
{
    return begin(link, SV_AC710_AUX_HAPTIC_PLAY_CUSTOM, 0, generation, custom);
}

sv_ac710_aux_step_t sv_mic_v7_poll(sv_mic_v7_link_t *link, uint32_t now, uint8_t payload[4])
{
    if (!link->channel || link->done) {
        return SV_AC710_AUX_IDLE;
    }
    if (link->action != SV_MIC_V7_PING && link->channel != SLASHVIBE_MIC_UART_CHANNEL_POWER) {
        /* RX omits the radio generation and TX clears its deduplication cache on
         * reconnect. Retry cursor queries only. After a haptic or calibration
         * timeout the caller reads back the state to avoid replaying the action. */
        if (link->sent) {
            if (now - link->sent_ms < SV_AC710_AUX_RETRY_MS) {
                return SV_AC710_AUX_WAIT;
            }
            sv_ac710_aux_cancel(&link->aux, link->channel);
            return SV_AC710_AUX_TIMEOUT;
        }
        sv_ac710_aux_step_t step = sv_ac710_aux_poll(&link->aux, link->channel, now, payload);
        if (step == SV_AC710_AUX_SEND && payload[0] != SV_AC710_AUX_GET_CURSOR &&
            (link->action == SV_AC710_AUX_HAPTIC_PLAY ||
             link->action == SV_AC710_AUX_IMU_START_CALIBRATION ||
             link->action == SV_AC710_AUX_IMU_RECALIBRATE)) {
            link->sent = true;
            link->sent_ms = now;
        }
        return step;
    }

    /* PING and power commands lack an AUX transaction cache. Query the
     * inactivity timeout if its write times out. */
    if (link->sent) {
        return now - link->sent_ms >= SIMPLE_TIMEOUT_MS ? SV_AC710_AUX_TIMEOUT : SV_AC710_AUX_WAIT;
    }
    link->token = next_token(link->token);
    if (link->action == SV_MIC_V7_PING) {
        payload[0] = SV_MIC_V7_PING;
        payload[1] = link->token;
        payload[2] = 0xa5;
        payload[3] = 0x5a;
    } else if (!slashvibe_ac710_power_request(link->action, link->token, link->arg, payload)) {
        return SV_AC710_AUX_IDLE;
    }
    link->sent = true;
    link->sent_ms = now;
    return SV_AC710_AUX_SEND;
}

sv_ac710_aux_step_t sv_mic_v7_poll_request(sv_mic_v7_link_t *link, uint32_t now,
    uint8_t payload[SV_AC710_AUX_HAPTIC_CUSTOM_SIZE], uint16_t *length)
{
    if (!length) {
        return SV_AC710_AUX_IDLE;
    }
    *length = 0;
    if (!link || !link->channel || link->done || !payload) {
        return SV_AC710_AUX_IDLE;
    }
    if (link->action == SV_AC710_AUX_HAPTIC_PLAY_CUSTOM) {
        return sv_ac710_aux_poll_request(&link->aux, link->channel, now, payload, length);
    }
    sv_ac710_aux_step_t step = sv_mic_v7_poll(link, now, payload);
    if (step == SV_AC710_AUX_SEND) {
        *length = SV_AC710_AUX_CONTROL_SIZE;
    }
    return step;
}

void sv_mic_v7_end(sv_mic_v7_link_t *link)
{
    sv_ac710_aux_cancel(&link->aux, link->channel);
    link->channel = 0;
    link->done = false;
}

void sv_mic_v7_power(sv_mic_v7_link_t *link, const slashvibe_ac710_power_t *power)
{
    if (link->channel != SLASHVIBE_MIC_UART_CHANNEL_POWER || !link->sent || link->done ||
        power->sequence != link->token) {
        return;
    }
    if (link->action == SV_MIC_V7_BATTERY) {
        if (power->kind == 2) {
            link->reply = (sv_mic_v7_reply_t){
                .transaction = power->sequence,
                .value = power->percent,
                .flags = power->flags,
            };
            link->done = true;
        }
        return;
    }
    bool voltage = link->action == SV_MIC_V7_VOLTAGE;
    if (voltage ? power->kind != 5 : (power->kind != 7 && power->kind != 9)) {
        return;
    }
    if ((power->kind == 9 || link->action == SV_MIC_V7_INACTIVITY_SET) &&
        power->inactivity_minutes != link->arg) {
        return;
    }
    link->reply = (sv_mic_v7_reply_t){
        .transaction = power->sequence,
        .error = power->error,
        .value = voltage ? power->voltage_mv : power->inactivity_minutes,
    };
    link->done = true;
}

static void receive_sample(sv_mic_v7_link_t *link, const uint8_t *data, uint64_t now)
{
    if (link->stream_closed) {
        return;
    }
    if (now - link->received_ms >= REBASE_MS) {
        sv_ac710_aux_sample_reset(&link->aux);
    }
    bool continuous = link->aux.have_sample;
    sv_ac710_imu_sample_t next;
    if (!sv_ac710_aux_sample(&link->aux, data, SV_AC710_AUX_SAMPLE_SIZE, &next)) {
        return;
    }
    if (!continuous) {
        ++link->sample.series;
    }
    link->sample.has_previous = continuous && !next.gap && !link->sample.axes.gap;
    link->sample.previous = link->sample.axes;
    link->previous_ms = link->received_ms;
    link->sample.axes = next;
    link->received_ms = now;
    link->sample.stamp.freshness = SV_MIC_FRESH;
    ++link->sample.received;
    link->sample.gaps += link->sample.axes.gap;
}

void sv_mic_v7_receive(sv_mic_v7_link_t *link, uint8_t channel, const uint8_t *data, size_t size,
                       uint64_t now)
{
    if (channel == SV_AC710_AUX_IMU && size == SV_AC710_AUX_SAMPLE_SIZE) {
        receive_sample(link, data, now);
        return;
    }
    if (channel != link->channel || link->done || size != SV_AC710_AUX_CONTROL_SIZE) {
        return;
    }
    if (link->action == SV_MIC_V7_PING) {
        if (!link->sent || data[0] != 0x1f || data[1] != link->token || data[2] != 0xa5 ||
            data[3] != 0x5a) {
            return;
        }
        link->reply = (sv_mic_v7_reply_t){.transaction = link->token};
    } else {
        bool had_sample = link->aux.have_sample;
        sv_ac710_aux_reply_t reply;
        if (!sv_ac710_aux_receive(&link->aux, channel, data, size, &reply)) {
            return;
        }
        if (reply.action == SV_AC710_AUX_GET_CURSOR) {
            /* The echoed tag may overlap an error code. Only the cursor is data. */
            link->reply = (sv_mic_v7_reply_t){.value = reply.tid, .transaction = reply.tid};
            link->done = true;
            return;
        }
        link->reply = (sv_mic_v7_reply_t){
            .transaction = reply.tid,
            .value = reply.result,
            .error = reply.result >= SV_AC710_AUX_INVALID ? reply.result : 0,
        };
        if (channel == SV_AC710_AUX_IMU && !link->reply.error) {
            if (reply.action == SV_AC710_AUX_IMU_CLOSE_STREAM ||
                (reply.action == SV_AC710_AUX_IMU_GET_STREAM &&
                 (reply.result == 0x10 || reply.result == 0x13))) {
                link->stream_closed = true;
                link->sample.streaming = false;
                link->sample.stream_generation = 0;
                sv_ac710_aux_sample_reset(&link->aux);
            } else if (reply.action == SV_AC710_AUX_IMU_GET_STREAM && link->stream_closed) {
                /* A status query can restore snapshots after a lost OPEN reply.
                 * Event delivery still requires an explicit OPEN in this session. */
                link->stream_closed = false;
                sv_ac710_aux_sample_reset(&link->aux);
            } else if (reply.action == SV_AC710_AUX_IMU_OPEN_STREAM) {
                /* A repeated OPEN on the same live stream must not rebase
                 * sequence validation or enable a duplicate delivery. */
                if (link->sample.streaming && link->sample.stream_generation == link->generation &&
                    had_sample) {
                    link->aux.have_sample = true;
                    link->aux.sample_sequence = link->sample.axes.sequence;
                }
                link->stream_closed = false;
                link->sample.streaming = true;
                link->sample.stream_generation = link->generation;
            }
            if (!link->aux.have_sample) {
                link->sample.stamp.freshness = SV_MIC_NO_SAMPLE;
            }
        }
    }
    link->done = true;
}

sv_mic_imu_snapshot_t sv_mic_v7_snapshot(const sv_mic_v7_link_t *link, uint64_t now)
{
    sv_mic_imu_snapshot_t sample = link->sample;
    if (sample.stamp.freshness != SV_MIC_NO_SAMPLE) {
        if (sample.has_previous) {
            uint64_t previous_age = now - link->previous_ms;
            sample.previous_age_ms = previous_age > UINT32_MAX ? UINT32_MAX : (uint32_t)previous_age;
        }
        uint64_t age = now - link->received_ms;
        sample.stamp.age_ms = age > UINT32_MAX ? UINT32_MAX : (uint32_t)age;
        if (age > SAMPLE_FRESH_MS) {
            sample.stamp.freshness = SV_MIC_STALE;
        }
    }
    return sample;
}
