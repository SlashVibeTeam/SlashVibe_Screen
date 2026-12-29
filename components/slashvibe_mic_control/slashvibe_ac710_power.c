#include "slashvibe_ac710_power.h"


static uint16_t u16le(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}

bool slashvibe_ac710_power_decode(const uint8_t *p, size_t length,
                                 slashvibe_ac710_power_t *power)
{
    if (p == NULL || power == NULL || length != 4u || (p[0] >> 4) != 1u)
        return false;
    slashvibe_ac710_power_t out = {0};
    out.kind = p[0] & 0x0fu;
    out.sequence = p[1];
    if (out.kind == 2u || out.kind == 3u) {
        out.percent = p[2];
        out.flags = p[3];
        out.measurement_valid = (p[3] & 1u) != 0u;
        if ((p[3] & 0xa0u) != 0u ||
            (out.measurement_valid ? p[2] > 100u : p[2] != 0xffu)) return false;
        out.external_power = (p[3] & 2u) != 0u;
        out.charging = (p[3] & 4u) != 0u;
        out.full = (p[3] & 8u) != 0u;
        out.low = (p[3] & 16u) != 0u;
        out.external_weak = (p[3] & 64u) != 0u;
    } else if (out.kind == 5u) {
        out.voltage_mv = u16le(p + 2);
        out.measurement_valid = out.voltage_mv != 0xffffu;
    } else if (out.kind == 7u || out.kind == 9u) {
        out.inactivity_minutes = p[2];
        if (out.kind == 9u) {
            if (p[3] < 1u || p[3] > 3u) return false;
            out.error = p[3];
        } else out.inactivity_status = p[3];
    } else return false;
    *power = out;
    return true;
}

bool slashvibe_ac710_power_decode_v7(const uint8_t *payload, size_t length,
                                    slashvibe_ac710_power_t *power)
{
    slashvibe_ac710_power_t out;
    if (power == NULL || !slashvibe_ac710_power_decode(payload, length, &out)) {
        return false;
    }
    /* V7 TX sv_power_manager reports charging, full or weak supply only with
     * external power. These flags are mutually exclusive. Invalid voltage is
     * 0xffff. An invalid charge level cannot carry the low-battery flag. */
    if (out.kind == 2u || out.kind == 3u) {
        const unsigned charge_states = out.charging + out.full + out.external_weak;
        if (charge_states > 1u || (charge_states && !out.external_power) ||
            (out.low && !out.measurement_valid)) {
            return false;
        }
    } else if (out.kind == 5u && out.measurement_valid) {
        if (out.voltage_mv < 2500u || out.voltage_mv > 4250u) {
            return false;
        }
    } else if (out.kind == 7u && out.inactivity_status != 0u) {
        return false;
    }
    *power = out;
    return true;
}

bool slashvibe_ac710_power_request(uint8_t action, uint8_t seq, uint8_t value, uint8_t payload[4])
{
    if (payload == NULL) {
        return false;
    }
    switch (action) {
    case 0x11u:
    case 0x14u:
    case 0x16u:
        if (value != 0u) {
            return false;
        }
        break;
    case 0x18u:
        break;
    default:
        return false;
    }
    payload[0] = action;
    payload[1] = seq;
    payload[2] = value;
    payload[3] = 0u;
    return true;
}

void slashvibe_ac710_power_query(uint8_t sequence, uint8_t payload[4])
{
    (void)slashvibe_ac710_power_request(0x11u, sequence, 0u, payload);
}
