#include "sv_mic/sv_mic_power.h"
#include "telemetry.h"

esp_err_t sv_mic_tx_battery_read(sv_mic_tx_battery_t *out)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    slashvibe_ac710_power_t report;
    sv_mic_sample_t sample = sv_mic_telemetry_raw_power(&report);
    *out = (sv_mic_tx_battery_t){.sample = sample, .valid = report.measurement_valid,
        .percent = report.measurement_valid ? report.percent : 0,
        .charging = report.charging, .external_power = report.external_power, .flags = report.flags};
    return ESP_OK;
}
