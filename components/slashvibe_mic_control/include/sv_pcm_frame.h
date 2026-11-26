#pragma once

#include <stdint.h>

#define SV_MIC_PCM_RATE_HZ 32000u
#define SV_MIC_PCM_BITS_PER_SAMPLE 16u
#define SV_MIC_PCM_CAPTURE_TIMEOUT_MS 25u
#define SV_MIC_PCM_FRAME_MS 5u
#define SV_MIC_PCM_SAMPLES_PER_FRAME 160u

typedef struct {
    uint32_t connection_epoch;
    uint32_t route_revision;
    uint32_t route_generation;
    uint32_t frame_sequence;
    uint32_t flags;
    int16_t samples[SV_MIC_PCM_SAMPLES_PER_FRAME];
} sv_mic_pcm_frame_t;
