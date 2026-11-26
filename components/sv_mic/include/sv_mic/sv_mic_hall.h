#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "sv_mic_device.h"

typedef struct {
    sv_mic_sample_t sample;
    bool sample_valid;
    uint16_t raw_adc;
    uint16_t physical_mv;
    uint8_t position;
} sv_mic_tx_hall_t;

#ifdef __cplusplus
extern "C" {
#endif

/* Only complete streamed samples are published; command replies are separate. */
esp_err_t sv_mic_tx_hall_read(sv_mic_tx_hall_t *out);

#ifdef __cplusplus
}
#endif
