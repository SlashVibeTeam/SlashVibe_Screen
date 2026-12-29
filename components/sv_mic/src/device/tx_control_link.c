#include "tx_control_link.h"
#include "slashvibe_mic_control_protocol.h"

enum { SAMPLE_FRESH_MS = 100, REBASE_MS = 500, SIMPLE_TIMEOUT_MS = 750 };

void sv_mic_tx_link_reset(sv_mic_tx_link_t *link)
{
    sv_ac710_aux_reset(&link->aux);
    link->channel = 0;
    link->done = false;
    link->stream_closed = false;
    link->sample = (sv_mic_imu_snapshot_t){0};
}

void sv_mic_tx_link_note_ota(sv_mic_tx_link_t *link, uint8_t opcode)
{
    /* RX OTA queries briefly use UART. Only BEGIN suspends radio traffic. */
    if (opcode == 1u) {
        sv_mic_tx_link_reset(link);
    }
}

static uint8_t next_token(uint8_t token)
{
    return token == UINT8_MAX ? 1u : token + 1u;
}

bool sv_mic_tx_link_background_query(sv_mic_tx_link_t *link, uint8_t payload[4])
{
    if (link->channel) {
        return false;
    }
    /* Share the sequence space so a late poll cannot satisfy a foreground refresh. */
    link->token = next_token(link->token);
    slashvibe_ac710_power_query(link->token, payload);
    return true;
}

/* Return a nonzero channel only after starting an AUX transaction. */
static uint8_t begin_aux(sv_ac710_aux_t *aux, uint8_t action, uint8_t arg,
                         const sv_ac710_haptic_custom_t *custom)
{
    if (action == SV_AC710_AUX_HAPTIC_PLAY_CUSTOM) {
        return sv_ac710_aux_begin_custom(aux, custom) ? SV_AC710_AUX_HAPTIC : 0;
    }
    if (action == SV_AC710_AUX_GET_CURSOR) {
        return sv_ac710_aux_cursor_begin(aux, arg) ? arg : 0;
    }
    uint8_t channel = SV_AC710_AUX_HAPTIC;
    if (action == SV_AC710_AUX_LED_GET || action == SV_AC710_AUX_LED_SET) {
        channel = SV_AC710_AUX_LED;
    } else if (action >= SV_AC710_AUX_IMU_GET_STREAM &&
               action <= SV_AC710_AUX_IMU_GET_CALIBRATION) {
        channel = SV_AC710_AUX_IMU;
    }
    return sv_ac710_aux_begin(aux, channel, action, arg) ? channel : 0;
}

static bool begin(sv_mic_tx_link_t *link, uint8_t action, uint8_t arg, uint32_t generation,
                  const sv_ac710_haptic_custom_t *custom)
{
    if (!link || link->channel) {
        return false;
    }
    uint8_t channel;
    if (action == SV_MIC_TX_PING) {
        if (arg) {
            return false;
        }
        channel = SLASHVIBE_MIC_UART_CHANNEL_CONTROL;
    } else if (action == SV_MIC_TX_BATTERY || action == SV_MIC_TX_VOLTAGE ||
               action == SV_MIC_TX_INACTIVITY_GET ||
               action == SV_MIC_TX_INACTIVITY_SET) {
        if (action != SV_MIC_TX_INACTIVITY_SET && arg) {
            return false;
        }
        channel = SLASHVIBE_MIC_UART_CHANNEL_POWER;
    } else {
        channel = begin_aux(&link->aux, action, arg, custom);
        if (!channel) {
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

bool sv_mic_tx_link_begin(sv_mic_tx_link_t *link, uint8_t action, uint8_t arg, uint32_t generation)
{
    return begin(link, action, arg, generation, NULL);
}

bool sv_mic_tx_link_begin_custom(sv_mic_tx_link_t *link, const sv_ac710_haptic_custom_t *custom,
                                 uint32_t generation)
{
    return begin(link, SV_AC710_AUX_HAPTIC_PLAY_CUSTOM, 0, generation, custom);
}

static sv_ac710_aux_step_t poll_standard_aux(sv_mic_tx_link_t *link, uint32_t now,
                                             uint8_t payload[SV_AC710_AUX_CONTROL_SIZE])
{
    /* RX omits the radio generation and TX clears its deduplication cache on reconnect.
     * Retry cursor queries only. Read back state after a haptic or calibration timeout. */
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

sv_ac710_aux_step_t sv_mic_tx_link_poll(sv_mic_tx_link_t *link, uint32_t now, uint8_t payload[4])
{
    if (!link->channel || link->done) {
        return SV_AC710_AUX_IDLE;
    }
    if (link->action != SV_MIC_TX_PING && link->channel != SLASHVIBE_MIC_UART_CHANNEL_POWER) {
        return poll_standard_aux(link, now, payload);
    }

    /* PING and power commands lack an AUX transaction cache. Query the
     * inactivity timeout if its write times out. */
    if (link->sent) {
        return now - link->sent_ms >= SIMPLE_TIMEOUT_MS ? SV_AC710_AUX_TIMEOUT : SV_AC710_AUX_WAIT;
    }
    link->token = next_token(link->token);
    if (link->action == SV_MIC_TX_PING) {
        payload[0] = SV_MIC_TX_PING;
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

sv_ac710_aux_step_t sv_mic_tx_link_poll_request(sv_mic_tx_link_t *link, uint32_t now,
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
    sv_ac710_aux_step_t step = sv_mic_tx_link_poll(link, now, payload);
    if (step == SV_AC710_AUX_SEND) {
        *length = SV_AC710_AUX_CONTROL_SIZE;
    }
    return step;
}

void sv_mic_tx_link_end(sv_mic_tx_link_t *link)
{
    sv_ac710_aux_cancel(&link->aux, link->channel);
    link->channel = 0;
    link->done = false;
}

void sv_mic_tx_link_power(sv_mic_tx_link_t *link, const slashvibe_ac710_power_t *power)
{
    if (link->channel != SLASHVIBE_MIC_UART_CHANNEL_POWER || !link->sent || link->done ||
        power->sequence != link->token) {
        return;
    }
    if (link->action == SV_MIC_TX_BATTERY) {
        if (power->kind == 2) {
            link->reply = (sv_mic_tx_reply_t){
                .transaction = power->sequence,
                .value = power->percent,
                .flags = power->flags,
            };
            link->done = true;
        }
        return;
    }
    bool voltage = link->action == SV_MIC_TX_VOLTAGE;
    if (voltage ? power->kind != 5 : (power->kind != 7 && power->kind != 9)) {
        return;
    }
    if ((power->kind == 9 || link->action == SV_MIC_TX_INACTIVITY_SET) &&
        power->inactivity_minutes != link->arg) {
        return;
    }
    link->reply = (sv_mic_tx_reply_t){
        .transaction = power->sequence,
        .error = power->error,
        .value = voltage ? power->voltage_mv : power->inactivity_minutes,
    };
    link->done = true;
}

static void receive_sample(sv_mic_tx_link_t *link, const uint8_t *data, uint64_t now)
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

static void apply_imu_reply(sv_mic_tx_link_t *link, const sv_ac710_aux_reply_t *reply,
                            bool had_sample)
{
    if (reply->action == SV_AC710_AUX_IMU_CLOSE_STREAM ||
        (reply->action == SV_AC710_AUX_IMU_GET_STREAM &&
         (reply->result == 0x10 || reply->result == 0x13))) {
        link->stream_closed = true;
        link->sample.streaming = false;
        link->sample.stream_generation = 0;
        sv_ac710_aux_sample_reset(&link->aux);
    } else if (reply->action == SV_AC710_AUX_IMU_GET_STREAM && link->stream_closed) {
        /* A status query can recover snapshots after a lost OPEN reply. Events require a session OPEN. */
        link->stream_closed = false;
        sv_ac710_aux_sample_reset(&link->aux);
    } else if (reply->action == SV_AC710_AUX_IMU_OPEN_STREAM) {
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

static bool receive_aux_reply(sv_mic_tx_link_t *link, const uint8_t *data)
{
    /* Decoding OPEN can reset the baseline. Remember whether a sample already existed. */
    const bool had_sample = link->aux.have_sample;
    sv_ac710_aux_reply_t reply;
    if (!sv_ac710_aux_receive(&link->aux, link->channel, data, SV_AC710_AUX_CONTROL_SIZE, &reply)) {
        return false;
    }
    if (reply.action == SV_AC710_AUX_GET_CURSOR) {
        /* A cursor reply tag may equal an error code. Only tid holds the cursor. */
        link->reply = (sv_mic_tx_reply_t){.value = reply.tid, .transaction = reply.tid};
        return true;
    }
    link->reply = (sv_mic_tx_reply_t){
        .transaction = reply.tid,
        .value = reply.result,
        .error = reply.result >= SV_AC710_AUX_INVALID ? reply.result : 0,
    };
    if (link->channel == SV_AC710_AUX_IMU && !link->reply.error) {
        apply_imu_reply(link, &reply, had_sample);
    }
    return true;
}

void sv_mic_tx_link_receive(sv_mic_tx_link_t *link, uint8_t channel, const uint8_t *data,
                            size_t size, uint64_t now)
{
    if (channel == SV_AC710_AUX_IMU && size == SV_AC710_AUX_SAMPLE_SIZE) {
        receive_sample(link, data, now);
        return;
    }
    if (channel != link->channel || link->done || size != SV_AC710_AUX_CONTROL_SIZE) {
        return;
    }
    if (link->action == SV_MIC_TX_PING) {
        if (!link->sent || data[0] != 0x1f || data[1] != link->token || data[2] != 0xa5 ||
            data[3] != 0x5a) {
            return;
        }
        link->reply = (sv_mic_tx_reply_t){.transaction = link->token};
    } else if (!receive_aux_reply(link, data)) {
        return;
    }
    link->done = true;
}

sv_mic_imu_snapshot_t sv_mic_imu_snapshot(const sv_mic_tx_link_t *link, uint64_t now)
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
