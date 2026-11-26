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

void slashvibe_ac710_power_query(uint8_t sequence, uint8_t payload[4])
{
    if (payload == NULL) return;
    payload[0] = 0x11u;
    payload[1] = sequence;
    payload[2] = 0u;
    payload[3] = 0u;
}
