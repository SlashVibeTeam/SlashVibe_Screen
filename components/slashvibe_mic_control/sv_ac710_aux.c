#include "sv_ac710_aux.h"

static sv_ac710_aux_channel_t *get_channel(sv_ac710_aux_t *s, uint8_t channel)
{
    if (!s) {
        return NULL;
    }
    switch (channel) {
    case SV_AC710_AUX_LED: return &s->channels[0];
    case SV_AC710_AUX_IMU: return &s->channels[1];
    case SV_AC710_AUX_HAPTIC: return &s->channels[2];
    default: return NULL;
    }
}

static uint16_t read_u16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static int16_t read_i16(const uint8_t *p)
{
    int32_t value = read_u16(p);
    return (int16_t)(value > INT16_MAX ? value - 65536 : value);
}

static uint16_t next_tid(uint16_t previous)
{
    return previous == UINT16_MAX ? 1u : previous + 1u;
}

static void forget_transaction(sv_ac710_aux_channel_t *c)
{
    *c = (sv_ac710_aux_channel_t){.tag = c->tag};
}

void sv_ac710_aux_reset(sv_ac710_aux_t *s)
{
    if (!s) {
        return;
    }
    for (size_t i = 0; i < sizeof(s->channels) / sizeof(s->channels[0]); ++i) {
        forget_transaction(&s->channels[i]);
    }
    sv_ac710_aux_sample_reset(s);
}

bool sv_ac710_haptic_custom_valid(const sv_ac710_haptic_custom_t *custom)
{
    return custom && custom->strength >= 1 && custom->strength <= 100 &&
           custom->frequency_hz >= 165 && custom->frequency_hz <= 185 &&
           custom->duration_ms >= 10 && custom->duration_ms <= 45 &&
           custom->count >= 1 && custom->count <= 3 &&
           (custom->count == 1 ? custom->interval_ms == 0 :
            (custom->interval_ms >= 45 && custom->interval_ms <= 250));
}

bool sv_ac710_aux_valid(uint8_t channel, uint8_t action, uint8_t arg)
{
    if (action == SV_AC710_AUX_GET_CURSOR) {
        return arg != 0 && (channel == SV_AC710_AUX_LED || channel == SV_AC710_AUX_IMU ||
                            channel == SV_AC710_AUX_HAPTIC);
    }
    switch (channel) {
    case SV_AC710_AUX_LED:
        return (action == SV_AC710_AUX_LED_GET && arg == 0) ||
               (action == SV_AC710_AUX_LED_SET && arg <= 1);
    case SV_AC710_AUX_IMU:
        return action >= SV_AC710_AUX_IMU_GET_STREAM &&
               action <= SV_AC710_AUX_IMU_GET_CALIBRATION && arg == 0;
    case SV_AC710_AUX_HAPTIC:
        if (action == SV_AC710_AUX_HAPTIC_ENABLE) {
            return arg <= 1 || arg == SV_AC710_AUX_HAPTIC_QUERY;
        }
        if (action == SV_AC710_AUX_HAPTIC_PLAY) {
            return arg >= 1 && arg <= 4;
        }
        return (action == SV_AC710_AUX_HAPTIC_GET_STATE ||
                action == SV_AC710_AUX_HAPTIC_STOP) && arg == 0;
    default:
        return false;
    }
}

static bool begin(sv_ac710_aux_t *s, uint8_t channel, uint8_t action, uint8_t arg)
{
    sv_ac710_aux_channel_t *c = get_channel(s, channel);
    if (!c || c->action) {
        return false;
    }
    c->action = action;
    c->arg = arg;
    c->attempts = 0;
    if (action == SV_AC710_AUX_GET_CURSOR) {
        c->synced = false;
        c->tag = arg;
    } else if (!c->synced) {
        c->tag = c->tag == UINT8_MAX ? 1u : c->tag + 1u;
    } else {
        c->tid = next_tid(c->tid);
    }
    return true;
}

bool sv_ac710_aux_begin(sv_ac710_aux_t *s, uint8_t channel, uint8_t action, uint8_t arg)
{
    return sv_ac710_aux_valid(channel, action, arg) && begin(s, channel, action, arg);
}

bool sv_ac710_aux_begin_custom(sv_ac710_aux_t *s, const sv_ac710_haptic_custom_t *custom)
{
    if (!sv_ac710_haptic_custom_valid(custom) ||
        !begin(s, SV_AC710_AUX_HAPTIC, SV_AC710_AUX_HAPTIC_PLAY_CUSTOM, custom->strength)) {
        return false;
    }
    s->custom = *custom;
    return true;
}

bool sv_ac710_aux_cursor_begin(sv_ac710_aux_t *s, uint8_t channel)
{
    sv_ac710_aux_channel_t *c = get_channel(s, channel);
    if (!c) {
        return false;
    }
    uint8_t tag = c->tag == UINT8_MAX ? 1u : c->tag + 1u;
    return sv_ac710_aux_begin(s, channel, SV_AC710_AUX_GET_CURSOR, tag);
}

void sv_ac710_aux_cancel(sv_ac710_aux_t *s, uint8_t channel)
{
    sv_ac710_aux_channel_t *c = get_channel(s, channel);
    if (c && c->action) {
        forget_transaction(c);
    }
}

static sv_ac710_aux_step_t poll_request(sv_ac710_aux_t *s, uint8_t channel,
                                        uint32_t now_ms, uint8_t *out, uint16_t *length)
{
    sv_ac710_aux_channel_t *c = get_channel(s, channel);
    if (!c || !c->action || !out || (!length && c->action == SV_AC710_AUX_HAPTIC_PLAY_CUSTOM)) {
        return SV_AC710_AUX_IDLE;
    }
    const bool custom = c->synced && c->action == SV_AC710_AUX_HAPTIC_PLAY_CUSTOM;
    const unsigned attempts = custom ? 1u : SV_AC710_AUX_MAX_ATTEMPTS;
    if (!c->attempts) {
        c->started_ms = now_ms;
    } else if (now_ms - c->started_ms >= SV_AC710_AUX_RETRY_MS * attempts) {
        /* Include scheduling delays so a long pause cannot replay a haptic or calibration request. */
        forget_transaction(c);
        return SV_AC710_AUX_TIMEOUT;
    } else if (now_ms - c->sent_ms < SV_AC710_AUX_RETRY_MS) {
        return SV_AC710_AUX_WAIT;
    }

    uint16_t tid = c->synced ? c->tid : 0;
    out[0] = c->synced ? c->action : SV_AC710_AUX_GET_CURSOR;
    out[1] = (uint8_t)tid;
    out[2] = (uint8_t)(tid >> 8);
    out[3] = c->synced ? c->arg : c->tag;
    if (custom) {
        out[4] = s->custom.frequency_hz;
        out[5] = s->custom.duration_ms;
        out[6] = s->custom.count;
        out[7] = s->custom.interval_ms;
    }
    if (length) {
        *length = custom ? SV_AC710_AUX_HAPTIC_CUSTOM_SIZE : SV_AC710_AUX_CONTROL_SIZE;
    }
    c->sent_ms = now_ms;
    ++c->attempts;
    return SV_AC710_AUX_SEND;
}

sv_ac710_aux_step_t sv_ac710_aux_poll(sv_ac710_aux_t *s, uint8_t channel,
                                      uint32_t now_ms, uint8_t out[4])
{
    return poll_request(s, channel, now_ms, out, NULL);
}

sv_ac710_aux_step_t sv_ac710_aux_poll_request(sv_ac710_aux_t *s, uint8_t channel,
    uint32_t now_ms, uint8_t out[SV_AC710_AUX_HAPTIC_CUSTOM_SIZE], uint16_t *length)
{
    if (!length) {
        return SV_AC710_AUX_IDLE;
    }
    *length = 0;
    return poll_request(s, channel, now_ms, out, length);
}

static bool valid_result(const sv_ac710_aux_channel_t *c, uint8_t value)
{
    if (value == SV_AC710_AUX_DISABLED) {
        return c->action == SV_AC710_AUX_HAPTIC_PLAY ||
               c->action == SV_AC710_AUX_HAPTIC_PLAY_CUSTOM;
    }
    if (value >= SV_AC710_AUX_INVALID) {
        return value <= SV_AC710_AUX_STALE;
    }
    switch (c->action) {
    case SV_AC710_AUX_LED_GET: return value == 0x10 || value == 0x11;
    case SV_AC710_AUX_LED_SET: return value == 0x10 + c->arg;
    case SV_AC710_AUX_IMU_GET_STREAM: return value >= 0x10 && value <= 0x13;
    case SV_AC710_AUX_HAPTIC_GET_STATE: return value >= 0x10 && value <= 0x14;
    case SV_AC710_AUX_HAPTIC_ENABLE:
        return c->arg == SV_AC710_AUX_HAPTIC_QUERY ? (value == 0x10 || value == 0x11)
                                                   : value == 0x10 + c->arg;
    case SV_AC710_AUX_IMU_OPEN_STREAM:
    case SV_AC710_AUX_IMU_START_CALIBRATION:
        return value <= 1;
    case SV_AC710_AUX_IMU_CLOSE_STREAM:
    case SV_AC710_AUX_IMU_CANCEL_CALIBRATION:
    case SV_AC710_AUX_HAPTIC_STOP:
        return value == 0;
    case SV_AC710_AUX_IMU_RECALIBRATE:
    case SV_AC710_AUX_HAPTIC_PLAY:
    case SV_AC710_AUX_HAPTIC_PLAY_CUSTOM:
        return value == 1;
    case SV_AC710_AUX_IMU_GET_CALIBRATION:
        return value <= 104; /* 0-99 indicate progress, 100-104 a result or no calibration. */
    default:
        return false;
    }
}

bool sv_ac710_aux_receive(sv_ac710_aux_t *s, uint8_t channel, const uint8_t *payload,
                          size_t length, sv_ac710_aux_reply_t *reply)
{
    sv_ac710_aux_channel_t *c = get_channel(s, channel);
    if (!c || !c->action || !c->attempts || !payload || !reply ||
        length != SV_AC710_AUX_CONTROL_SIZE) {
        return false;
    }
    uint16_t tid = read_u16(payload + 1);
    uint8_t value = payload[3];
    if (!c->synced) {
        /* Byte four of a GET_CURSOR reply is always the tag, even in the range 0x80-0x84. */
        if (payload[0] != SV_AC710_AUX_GET_CURSOR || value != c->tag) {
            return false;
        }
        c->synced = true;
        c->tid = tid;
        if (c->action != SV_AC710_AUX_GET_CURSOR) {
            c->tid = next_tid(tid);
            c->attempts = 0;
            return false;
        }
    } else {
        if (payload[0] != c->action || tid != c->tid || !valid_result(c, value)) {
            return false;
        }
        if (value == SV_AC710_AUX_STALE) {
            /* End this operation. Resynchronize on the next explicit request. */
            c->synced = false;
        } else if (value < SV_AC710_AUX_INVALID &&
                   (c->action == SV_AC710_AUX_IMU_OPEN_STREAM ||
                    c->action == SV_AC710_AUX_IMU_CLOSE_STREAM ||
                    c->action == SV_AC710_AUX_IMU_RECALIBRATE ||
                    (c->action == SV_AC710_AUX_IMU_START_CALIBRATION && value == 1) ||
                    (c->action == SV_AC710_AUX_IMU_GET_CALIBRATION && value < 100))) {
            sv_ac710_aux_sample_reset(s);
        }
    }
    *reply = (sv_ac710_aux_reply_t){
        .channel = channel, .action = c->action, .tid = tid, .result = value,
    };
    c->action = 0;
    return true;
}

void sv_ac710_aux_sample_reset(sv_ac710_aux_t *s)
{
    if (s) {
        s->have_sample = false;
        s->sample_sequence = 0;
    }
}

bool sv_ac710_aux_sample(sv_ac710_aux_t *s, const uint8_t *payload, size_t length,
                         sv_ac710_imu_sample_t *sample)
{
    if (!s || !payload || !sample || length != SV_AC710_AUX_SAMPLE_SIZE) {
        return false;
    }
    uint8_t delta = s->have_sample ? (uint8_t)(payload[0] - s->sample_sequence) : 1;
    if (!delta) {
        return false;
    }
    *sample = (sv_ac710_imu_sample_t){
        .sequence = payload[0], .gap = (uint8_t)(delta - 1u),
        .ax = read_i16(payload + 1), .ay = read_i16(payload + 3), .az = read_i16(payload + 5),
        .gx = read_i16(payload + 7), .gy = read_i16(payload + 9), .gz = read_i16(payload + 11),
    };
    s->sample_sequence = sample->sequence;
    s->have_sample = true;
    return true;
}
