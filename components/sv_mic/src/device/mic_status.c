#include "telemetry.h"

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

enum { BATTERY_STALE_MS = 15000, HALL_MAX_FRESH_MS = 3000 };

typedef struct {
    uint64_t received_ms;
    bool present;
    bool stale;
} stamp_t;

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t acquisition_epoch;
static stamp_t power_stamp, hall_stamp;
static slashvibe_ac710_power_t power;
static slashvibe_mic_remote_snapshot_t hall;

static uint64_t clock_ms(void) { return (uint64_t)esp_timer_get_time() / 1000U; }

void sv_mic_telemetry_begin(uint32_t epoch)
{
    taskENTER_CRITICAL(&lock);
    acquisition_epoch = epoch;
    power_stamp = (stamp_t){0};
    hall_stamp = (stamp_t){0};
    taskEXIT_CRITICAL(&lock);
}

void sv_mic_telemetry_power(uint32_t epoch, const slashvibe_ac710_power_t *report)
{
    if(!epoch || !report || (report->kind != 2 && report->kind != 3)) return;
    taskENTER_CRITICAL(&lock);
    if(epoch == acquisition_epoch) {
        power = *report;
        power_stamp = (stamp_t){.received_ms = clock_ms(), .present = true};
    }
    taskEXIT_CRITICAL(&lock);
}

void sv_mic_telemetry_hall(uint32_t epoch, const slashvibe_mic_remote_snapshot_t *report)
{
    if(!epoch || !report) return;
    taskENTER_CRITICAL(&lock);
    if(epoch == acquisition_epoch) {
        hall = *report;
        hall_stamp = (stamp_t){.received_ms = clock_ms(), .present = true};
    }
    taskEXIT_CRITICAL(&lock);
}

bool sv_mic_telemetry_accept_power(uint32_t epoch, const uint8_t *data, size_t size)
{
    slashvibe_ac710_power_t report;
    if(!slashvibe_ac710_power_decode(data, size, &report)) return false;
    sv_mic_telemetry_power(epoch, &report);
    return true;
}

void sv_mic_telemetry_accept_hall(uint32_t epoch, slashvibe_mic_remote_collector_t *collector,
                                  const uint8_t *data, size_t size, uint32_t now)
{
    slashvibe_mic_remote_snapshot_t report;
    if(slashvibe_mic_remote_sample_feed(collector, data, size, now, &report))
        sv_mic_telemetry_hall(epoch, &report);
}

void sv_mic_telemetry_mark_stale(uint32_t epoch, bool battery, bool hall_sample)
{
    taskENTER_CRITICAL(&lock);
    if(epoch == acquisition_epoch) {
        if(battery) power_stamp.stale = true;
        if(hall_sample) hall_stamp.stale = true;
    }
    taskEXIT_CRITICAL(&lock);
}

static sv_mic_sample_t sample_locked(stamp_t stamp, uint32_t max_fresh_age)
{
    sv_mic_sample_t sample = {.epoch = acquisition_epoch, .freshness = SV_MIC_NO_SAMPLE};
    if(stamp.present) {
        uint64_t age = clock_ms() - stamp.received_ms;
        sample.age_ms = age > UINT32_MAX ? UINT32_MAX : (uint32_t)age;
        sample.freshness = !stamp.stale && age <= max_fresh_age ? SV_MIC_FRESH : SV_MIC_STALE;
    }
    return sample;
}

sv_mic_sample_t sv_mic_telemetry_raw_power(slashvibe_ac710_power_t *out)
{
    taskENTER_CRITICAL(&lock);
    sv_mic_sample_t sample = sample_locked(power_stamp, BATTERY_STALE_MS - 1);
    *out = power_stamp.present ? power : (slashvibe_ac710_power_t){0};
    taskEXIT_CRITICAL(&lock);
    return sample;
}

sv_mic_sample_t sv_mic_telemetry_raw_hall(slashvibe_mic_remote_snapshot_t *out)
{
    taskENTER_CRITICAL(&lock);
    sv_mic_sample_t sample = sample_locked(hall_stamp, HALL_MAX_FRESH_MS);
    *out = hall_stamp.present ? hall : (slashvibe_mic_remote_snapshot_t){0};
    taskEXIT_CRITICAL(&lock);
    return sample;
}
