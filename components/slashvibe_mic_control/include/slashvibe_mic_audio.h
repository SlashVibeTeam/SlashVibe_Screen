#ifndef SLASHVIBE_MIC_AUDIO_H
#define SLASHVIBE_MIC_AUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sv_pcm_frame.h"

typedef struct {
    uint32_t nonzero;
    uint32_t peak;
} slashvibe_mic_pcm_level_t;

/* Observe S16 samples without modifying them. Stride 2 selects one I2S slot. */
slashvibe_mic_pcm_level_t slashvibe_mic_audio_measure(
    const int16_t *samples, size_t count, size_t stride);

#ifdef __cplusplus
extern "C" {
#endif

#define SLASHVIBE_MIC_AUDIO_SAMPLE_RATE_HZ SV_MIC_PCM_RATE_HZ
#define SLASHVIBE_MIC_AUDIO_BITS_PER_SAMPLE SV_MIC_PCM_BITS_PER_SAMPLE
#define SLASHVIBE_MIC_AUDIO_FRAME_MS SV_MIC_PCM_FRAME_MS
#define SLASHVIBE_MIC_AUDIO_MONO_SAMPLES SV_MIC_PCM_SAMPLES_PER_FRAME
#define SLASHVIBE_MIC_AUDIO_I2S_SAMPLE_RATE_HZ 48000u
#define SLASHVIBE_MIC_AUDIO_I2S_MONO_SAMPLES 240u
#define SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE 2u
#define SLASHVIBE_MIC_AUDIO_I2S_WORDS \
    (SLASHVIBE_MIC_AUDIO_I2S_MONO_SAMPLES * SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE)
#define SLASHVIBE_MIC_AUDIO_UAC_PACKET_MS 1u
#define SLASHVIBE_MIC_AUDIO_UAC_MONO_SAMPLES 32u
#define SLASHVIBE_MIC_AUDIO_UAC_MIN_MONO_SAMPLES 31u
#define SLASHVIBE_MIC_AUDIO_UAC_MAX_MONO_SAMPLES 33u
#define SLASHVIBE_MIC_AUDIO_UAC_CHANNELS 2u
#define SLASHVIBE_MIC_AUDIO_UAC_SAMPLE_WORDS \
    (SLASHVIBE_MIC_AUDIO_UAC_MONO_SAMPLES * SLASHVIBE_MIC_AUDIO_UAC_CHANNELS)

typedef sv_mic_pcm_frame_t slashvibe_mic_audio_frame_t;

#define SLASHVIBE_MIC_AUDIO_RESAMPLER_HISTORY 97u

/* One instance per continuous I2S source; zero initialization is valid. */
typedef struct {
    int16_t history[SLASHVIBE_MIC_AUDIO_RESAMPLER_HISTORY];
    uint16_t next_history;
    uint8_t input_phase;
} slashvibe_mic_audio_resampler_t;

/* Reset on a missing input interval or source/route change, not each frame. */
void slashvibe_mic_audio_resampler_reset(slashvibe_mic_audio_resampler_t *state);

/* 48 kHz stereo slots (left only) -> 32 kHz mono; 240 -> 160 each 5 ms.
 * Arbitrary whole stereo sample chunks preserve filter and ratio phase.
 * Input/output must not overlap. Invalid arguments or insufficient output
 * capacity return zero without changing state/output; no dynamic allocation.
 * The causal anti-alias filter adds 1 ms (32 output samples) of delay.
 */
size_t slashvibe_mic_audio_resample_left_slots(
    slashvibe_mic_audio_resampler_t *state,
    const int16_t *slot_words,
    size_t slot_word_count,
    int16_t *mono_samples,
    size_t mono_capacity);

size_t slashvibe_mic_audio_extract_left_slots(const int16_t *slot_words,
                                              size_t slot_word_count,
                                              int16_t *mono_samples,
                                              size_t mono_capacity);
bool slashvibe_mic_audio_map_uac_stereo(
    const slashvibe_mic_audio_frame_t *frame,
    size_t mono_offset,
    size_t mono_sample_count,
    int16_t *stereo_samples,
    size_t stereo_capacity);
bool slashvibe_mic_audio_frame_matches_route(
    const slashvibe_mic_audio_frame_t *frame,
    uint32_t connection_epoch,
    uint32_t route_generation);

#ifdef __cplusplus
}
#endif

#endif
