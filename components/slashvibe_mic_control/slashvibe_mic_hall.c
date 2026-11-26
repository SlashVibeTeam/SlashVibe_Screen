#include "slashvibe_mic_hall.h"
#include <string.h>

bool slashvibe_mic_hall_request(uint16_t transaction, uint8_t operation, uint8_t p[4])
{
    if (!p || !transaction || operation > SLASHVIBE_MIC_HALL_CANCEL) return false;
    p[0] = 0x14;
    p[1] = (uint8_t)transaction;
    p[2] = operation;
    p[3] = (uint8_t)(transaction >> 8);
    return true;
}

void slashvibe_mic_hall_reply_init(slashvibe_mic_hall_reply_t *r, uint16_t transaction)
{
    memset(r, 0, sizeof(*r));
    r->transaction = transaction;
    r->invalid = transaction == 0;
}

void slashvibe_mic_hall_reply_feed(slashvibe_mic_hall_reply_t *r,
                                  const uint8_t *p, size_t length)
{
    if (!p || length != 4 || (p[0] != 0x15 && p[0] != 0x16)) return;
    if (((uint16_t)p[1] | ((uint16_t)p[2] << 8)) != r->transaction) return;
    if (p[0] == 0x15) {
        if (p[3] > 7 || (r->result_seen && r->result != p[3])) r->invalid = true;
        r->result = p[3];
        r->result_seen = true;
    } else {
        if ((p[3] & 0x80) || (p[3] & 7) > 5 || ((p[3] >> 5) & 3) > 2 ||
            (r->flags_seen && r->flags != p[3])) r->invalid = true;
        r->flags = p[3];
        r->flags_seen = true;
    }
}

bool slashvibe_mic_hall_reply_snapshot(const slashvibe_mic_hall_reply_t *r,
                                      slashvibe_mic_hall_snapshot_t *out)
{
    if (!out || r->invalid || !r->result_seen || !r->flags_seen) return false;
    *out = (slashvibe_mic_hall_snapshot_t){
        .transaction = r->transaction, .result = r->result, .state = r->flags & 7,
        .calibrated = (r->flags & 8) != 0, .sample_valid = (r->flags & 16) != 0,
        .position = (r->flags >> 5) & 3,
    };
    return true;
}

bool slashvibe_mic_remote_request(uint8_t token, uint8_t op, uint16_t value, uint8_t p[4])
{
    if (!p || !token || op > SLASHVIBE_REMOTE_LED ||
        (op == SLASHVIBE_REMOTE_QUERY && value != 0) ||
        (op == SLASHVIBE_REMOTE_START && value > 3290) ||
        (op == SLASHVIBE_REMOTE_RANGE && (value == 0 || value > 3290)) ||
        (op >= SLASHVIBE_REMOTE_STREAM && value > 1)) return false;
    p[0] = 0x20 | op; p[1] = token; p[2] = (uint8_t)value; p[3] = (uint8_t)(value >> 8);
    return true;
}
static bool remote_flags_valid(uint16_t flags)
{
    return !(flags & 0xf880) && (flags & 7) <= 5 && ((flags >> 5) & 3) <= 2;
}
static void remote_decode(slashvibe_mic_remote_snapshot_t *out, uint16_t flags)
{
    out->flags = flags;
    out->hall.state = flags & 7; out->hall.position = (flags >> 5) & 3;
    out->hall.calibrated = (flags & 8) != 0; out->hall.sample_valid = (flags & 16) != 0;
}
void slashvibe_mic_remote_reply_init(slashvibe_mic_remote_collector_t *r, uint8_t token, uint8_t op)
{
    memset(r, 0, sizeof(*r)); r->token = token; r->operation = op;
    r->invalid = !token || op > SLASHVIBE_REMOTE_LED;
}
static void remote_feed(slashvibe_mic_remote_collector_t *r, uint8_t index, uint16_t value)
{
    uint16_t bit = (uint16_t)(1u << index);
    if ((r->seen & bit) && r->values[index] != value) r->invalid = true;
    r->values[index] = value; r->seen |= bit;
}
void slashvibe_mic_remote_reply_feed(slashvibe_mic_remote_collector_t *r, const uint8_t *p, size_t length)
{
    if (!p || length != 4 || p[0] < 0x28 || p[0] > 0x2f || p[1] != r->token) return;
    uint16_t value = (uint16_t)p[2] | ((uint16_t)p[3] << 8);
    remote_feed(r, p[0] - 0x28, value);
    if ((p[0] == 0x28 && ((value & 255) != r->operation || (value >> 8) > 7)) ||
        (p[0] == 0x29 && !remote_flags_valid(value))) r->invalid = true;
}
bool slashvibe_mic_remote_reply_snapshot(const slashvibe_mic_remote_collector_t *r, slashvibe_mic_remote_snapshot_t *out)
{
    if (!out || r->invalid || r->seen != 0xff) return false;
    memset(out, 0, sizeof(*out)); remote_decode(out, r->values[1]);
    out->hall.transaction = r->token; out->hall.result = r->values[0] >> 8;
    out->normalized_mv = r->values[2]; out->baseline_mv = r->values[3]; out->range_mv = r->values[4];
    out->physical_mv = r->values[5]; out->raw_adc = r->values[6]; out->supply_mv = r->values[7];
    return true;
}
bool slashvibe_mic_remote_sample_feed(slashvibe_mic_remote_collector_t *r, const uint8_t *p, size_t length,
    uint32_t now, slashvibe_mic_remote_snapshot_t *out)
{
    if (!p || length != 4 || p[0] < 0x30 || p[0] > 0x38 || !out) return false;
    if (r->tracking && (uint32_t)(now - r->activity_ms) > 3000) memset(r, 0, sizeof(*r));
    uint8_t distance = (uint8_t)(p[1] - r->token);
    if (r->tracking && distance >= 128) return false;
    if (!r->tracking || distance != 0) {
        memset(r, 0, sizeof(*r)); r->tracking = true; r->token = p[1]; r->started_ms = now;
    }
    r->activity_ms = now;
    if ((uint32_t)(now - r->started_ms) > 240) r->invalid = true;
    if (r->seen == 0x1ff) return false; /* At most one publication per group. */
    remote_feed(r, p[0] - 0x30, (uint16_t)p[2] | ((uint16_t)p[3] << 8));
    if ((r->seen & 1) && !remote_flags_valid(r->values[0])) r->invalid = true;
    if (r->invalid || r->seen != 0x1ff) return false;
    memset(out, 0, sizeof(*out)); remote_decode(out, r->values[0]);
    out->device_time_ms = (uint32_t)r->values[1] | ((uint32_t)r->values[2] << 16);
    out->normalized_mv = r->values[3]; out->raw_adc = r->values[4]; out->physical_mv = r->values[5];
    out->supply_mv = r->values[6]; out->baseline_mv = r->values[7]; out->range_mv = r->values[8];
    out->sample_sequence = r->token; out->received_ms = now;
    return true;
}
