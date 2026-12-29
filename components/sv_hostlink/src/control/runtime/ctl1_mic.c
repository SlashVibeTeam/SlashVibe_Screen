#include "hostlink/ctl1_mic.h"

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#include <inttypes.h>
#include <stdio.h>
#include "sv_mic/sv_mic_hall.h"

static const char *freshness(sv_mic_freshness_t f)
{
    switch(f) {
    case SV_MIC_FRESH: return "fresh";
    case SV_MIC_STALE: return "stale";
    default: return "no_sample";
    }
}

static const char *battery_json(const sv_mic_tx_battery_t *power, char *out, size_t size)
{
    int n;
    if(power->sample.freshness == SV_MIC_NO_SAMPLE) {
        n = snprintf(out, size, "{\"freshness\":\"no_sample\",\"valid\":false}");
    } else {
        char percent[24] = "";
        if(power->valid) snprintf(percent, sizeof(percent), ",\"percent\":%u", (unsigned)power->percent);
        char flags[16] = "";
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
        snprintf(flags, sizeof(flags), ",\"flags\":%u", (unsigned)power->flags);
#endif
        n = snprintf(out, size, "{\"freshness\":\"%s\",\"valid\":%s%s%s,\"charging\":%s,"
            "\"external_power\":%s,\"age_ms\":%" PRIu32 "}", freshness(power->sample.freshness),
            power->valid ? "true" : "false", percent, flags, power->charging ? "true" : "false",
            power->external_power ? "true" : "false", power->sample.age_ms);
    }
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

const char *sv_ctl1_tx_battery(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)device;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    sv_mic_tx_battery_t power;
    if(sv_mic_tx_battery_read(&power) != ESP_OK) return "unavailable";
    return battery_json(&power, out, size);
}

const char *sv_ctl1_tx_hall(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)device;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    sv_mic_tx_hall_t hall;
    if(sv_mic_tx_hall_read(&hall) != ESP_OK) return "unavailable";
    int n;
    if(hall.sample.freshness == SV_MIC_NO_SAMPLE) {
        n = snprintf(out, size, "{\"freshness\":\"no_sample\",\"sample_valid\":false}");
    } else if(!hall.sample_valid) {
        n = snprintf(out, size, "{\"freshness\":\"%s\",\"sample_valid\":false,\"age_ms\":%" PRIu32 "}",
                     freshness(hall.sample.freshness), hall.sample.age_ms);
    } else {
        n = snprintf(out, size, "{\"freshness\":\"%s\",\"sample_valid\":true,\"raw_adc\":%u,"
            "\"physical_mv\":%u,\"position\":%u,\"age_ms\":%" PRIu32 "}", freshness(hall.sample.freshness),
            (unsigned)hall.raw_adc, (unsigned)hall.physical_mv, (unsigned)hall.position, hall.sample.age_ms);
    }
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

static bool same_power(const sv_mic_tx_battery_t *a, const sv_mic_tx_battery_t *b)
{
    return a->sample.epoch == b->sample.epoch && a->sample.freshness == b->sample.freshness &&
           a->valid == b->valid && a->percent == b->percent && a->charging == b->charging &&
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
           a->flags == b->flags &&
#endif
           a->external_power == b->external_power;
}

void sv_ctl1_poll_tx_power(sv_ctl1_power_events_t *e, sv_ctl1_stream_t *s)
{
    if(!s->session.ready || s->count || s->session.worker || s->quarantined) return;
    const uint32_t now = s->transport->now_ms();
    if(e->attempted && now - e->last_poll_ms < 250U) return;
    e->attempted = true;
    e->last_poll_ms = now;
    sv_mic_tx_battery_t power;
    if(sv_mic_tx_battery_read(&power) != ESP_OK ||
       (!e->sent && power.sample.freshness == SV_MIC_NO_SAMPLE) ||
       (e->sent && same_power(&e->last, &power))) return;
    char body[160];
    if(battery_json(&power, body, sizeof(body)) != NULL) return;
    if(sv_ctl1_stream_try_event(s, "TX", SV_CTL1_TX_BATTERY_EVENT, body)) {
        e->sent = true;
        e->last = power;
    }
}
