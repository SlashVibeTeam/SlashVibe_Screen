#include "sv_mic/sv_mic_hall.h"
#include "telemetry.h"

esp_err_t sv_mic_tx_hall_read(sv_mic_tx_hall_t *out)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    slashvibe_mic_remote_snapshot_t report;
    sv_mic_sample_t sample = sv_mic_telemetry_raw_hall(&report);
    *out = (sv_mic_tx_hall_t){.sample = sample, .sample_valid = report.hall.sample_valid};
    if(report.hall.sample_valid) {
        out->raw_adc = report.raw_adc;
        out->physical_mv = report.physical_mv;
        out->position = report.hall.position;
    }
    return ESP_OK;
}
