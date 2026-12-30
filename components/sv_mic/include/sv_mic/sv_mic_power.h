#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "sv_mic_device.h"

typedef struct {
    sv_mic_sample_t sample;
    bool valid;
    uint8_t percent;
    bool charging;
    bool external_power;
    uint8_t flags; /* Raw status bits from the TX battery report. */
} sv_mic_tx_battery_t;

#ifdef __cplusplus
extern "C" {
#endif

/* Copies the latest TX report. Does not query or start any hardware. */
esp_err_t sv_mic_tx_battery_read(sv_mic_tx_battery_t *out);

#ifdef __cplusplus
}
#endif
