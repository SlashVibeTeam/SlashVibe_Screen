#pragma once

#include "slashvibe_ac710_power.h"
#include "slashvibe_mic_hall.h"
#include "sv_mic/sv_mic_device.h"

void sv_mic_telemetry_begin(uint32_t epoch);
bool sv_mic_telemetry_accept_power(uint32_t epoch, const uint8_t *data, size_t size);
void sv_mic_telemetry_accept_hall(uint32_t epoch, slashvibe_mic_remote_collector_t *collector,
                                  const uint8_t *data, size_t size, uint32_t now);
void sv_mic_telemetry_power(uint32_t epoch, const slashvibe_ac710_power_t *report);
void sv_mic_telemetry_hall(uint32_t epoch, const slashvibe_mic_remote_snapshot_t *report);
void sv_mic_telemetry_mark_stale(uint32_t epoch, bool power, bool hall);
sv_mic_sample_t sv_mic_telemetry_raw_power(slashvibe_ac710_power_t *out);
sv_mic_sample_t sv_mic_telemetry_raw_hall(slashvibe_mic_remote_snapshot_t *out);
