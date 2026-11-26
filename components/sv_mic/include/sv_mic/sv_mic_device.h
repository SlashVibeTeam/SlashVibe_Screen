#pragma once

#include <stdint.h>

typedef enum {
    SV_MIC_NO_SAMPLE,
    SV_MIC_FRESH,
    SV_MIC_STALE,
} sv_mic_freshness_t;

/* age_ms saturates at UINT32_MAX. The epoch identifies the P4's RX acquisition
 * session, independent of the Mac's USB binding. */
typedef struct {
    sv_mic_freshness_t freshness;
    uint32_t age_ms;
    uint32_t epoch;
} sv_mic_sample_t;
