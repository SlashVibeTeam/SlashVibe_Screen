#include "slashvibe_mic_audio.h"

#include <limits.h>
#include <string.h>

slashvibe_mic_pcm_level_t slashvibe_mic_audio_measure(
    const int16_t *samples, size_t count, size_t stride)
{
    slashvibe_mic_pcm_level_t level = {0};
    if (samples == NULL || stride == 0u) return level;
    for (size_t i = 0u; i < count; ++i) {
        const int32_t value = samples[i * stride];
        const uint32_t magnitude = (uint32_t)(value < 0 ? -value : value);
        if (value != 0) level.nonzero++;
        if (magnitude > level.peak) level.peak = magnitude;
    }
    return level;
}

/* 2:3 rational FIR, 193 taps at the 96 kHz interpolation rate. Coefficients
 * are Q30, split h[2*k] / h[2*k+1]; phase 1 is padded with one zero.
 * Reproduce h[n] with 2 * (2*14000/96000) * sinc((2*14000/96000)*(n-96))
 * times Kaiser(193, beta=8.6), then normalize each phase to unity DC gain,
 * round to Q30, and apply the rounding residue to the central tap(s).
 * Passband: 0..12 kHz; stopband: 16..24 kHz. Group delay: 96/96000 s.
 * Maximum phase coefficient L1 norm is < 2.17, so a 64-bit accumulator
 * safely covers every int16 input, including filter overshoot.
 */
static const int32_t s_resampler_coefficients[2][SLASHVIBE_MIC_AUDIO_RESAMPLER_HISTORY] = {
    {
        0, -17977, 15756, 34722, -62732, -26579, 141203, -49035,
        -215727, 227654, 205001, -497862, 0, 761176, -480262, -820984,
        1206194, 429434, -1963991, 598166, 2342564, -2227487, -1825896, 4071884,
        0, -5365565, 3172626, 5110824, -7112610, -2410376, 10542648, -3085077,
        -11662392, 10755541, 8593746, -18780937, 0, 24208167, -14313651, -23268641,
        33045711, 11591334, -53465585, 16931067, 71947211, -79296407, -84848466, 329559959,
        626353126, 329559959, -84848466, -79296407, 71947211, 16931067, -53465585, 11591334,
        33045711, -23268641, -14313651, 24208167, 0, -18780937, 8593746, 10755541,
        -11662392, -3085077, 10542648, -2410376, -7112610, 5110824, 3172626, -5365565,
        0, 4071884, -1825896, -2227487, 2342564, 598166, -1963991, 429434,
        1206194, -820984, -480262, 761176, 0, -497862, 205001, 227654,
        -215727, -49035, 141203, -26579, -62732, 34722, 15756, -17977,
        0
    },
    {
        -10813, -9389, 39320, -7829, -80026, 73555, 99845, -201171,
        -37038, 360833, -176188, -456483, 564355, 333305, -1048049, 166135,
        1405635, -1099769, -1297889, 2311492, 381246, -3364553, 1502240, 3588024,
        -4118571, -2272814, 6716465, -1005946, -8081890, 6033203, 6825176, -11705990,
        -1868090, 16029121, -6994395, -16418215, 18637251, 10243582, -30402039, 4619354,
        38124832, -29714025, -35869237, 67717080, 12474981, -134065943, 86853695, 542076539,
        542076539, 86853695, -134065943, 12474981, 67717080, -35869237, -29714025, 38124832,
        4619354, -30402039, 10243582, 18637251, -16418215, -6994395, 16029121, -1868090,
        -11705990, 6825176, 6033203, -8081890, -1005946, 6716465, -2272814, -4118571,
        3588024, 1502240, -3364553, 381246, 2311492, -1297889, -1099769, 1405635,
        166135, -1048049, 333305, 564355, -456483, -176188, 360833, -37038,
        -201171, 99845, 73555, -80026, -7829, 39320, -9389, -10813,
        0
    }
};

void slashvibe_mic_audio_resampler_reset(slashvibe_mic_audio_resampler_t *state)
{
    if (state != NULL) memset(state, 0, sizeof(*state));
}

size_t slashvibe_mic_audio_resample_left_slots(
    slashvibe_mic_audio_resampler_t *state,
    const int16_t *slot_words,
    size_t slot_word_count,
    int16_t *mono_samples,
    size_t mono_capacity)
{
    if (state == NULL || slot_words == NULL || mono_samples == NULL ||
        slot_word_count == 0u ||
        slot_word_count % SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE != 0u ||
        slot_word_count > SIZE_MAX / sizeof(*slot_words) ||
        state->input_phase >= 3u ||
        state->next_history >= SLASHVIBE_MIC_AUDIO_RESAMPLER_HISTORY) {
        return 0u;
    }
    const size_t input_count = slot_word_count / SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE;
    size_t output_count = (input_count / 3u) * 2u;
    for (size_t i = 0u; i < input_count % 3u; ++i) {
        if ((state->input_phase + i) % 3u != 2u) ++output_count;
    }
    if (output_count > mono_capacity) return 0u;

    const uintptr_t input_address = (uintptr_t)slot_words;
    const uintptr_t output_address = (uintptr_t)mono_samples;
    if ((output_address >= input_address &&
         output_address - input_address < slot_word_count * sizeof(*slot_words)) ||
        (input_address > output_address &&
         input_address - output_address < output_count * sizeof(*mono_samples))) {
        return 0u;
    }

    size_t written = 0u;
    for (size_t i = 0u; i < input_count; ++i) {
        state->history[state->next_history] =
            slot_words[i * SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE];
        if (++state->next_history == SLASHVIBE_MIC_AUDIO_RESAMPLER_HISTORY) {
            state->next_history = 0u;
        }
        if (state->input_phase != 2u) {
            const int32_t *coefficients = s_resampler_coefficients[state->input_phase];
            size_t position = state->next_history;
            int64_t accumulator = 0;
            for (size_t tap = 0u; tap < SLASHVIBE_MIC_AUDIO_RESAMPLER_HISTORY; ++tap) {
                if (position == 0u) position = SLASHVIBE_MIC_AUDIO_RESAMPLER_HISTORY;
                accumulator += (int64_t)coefficients[tap] * state->history[--position];
            }
            const int64_t scale = INT64_C(1) << 30;
            const int64_t rounded = accumulator >= 0 ?
                (accumulator + scale / 2) / scale :
                -((-accumulator + scale / 2) / scale);
            mono_samples[written++] = rounded > INT16_MAX ? INT16_MAX :
                                      rounded < INT16_MIN ? INT16_MIN : (int16_t)rounded;
        }
        if (++state->input_phase == 3u) state->input_phase = 0u;
    }
    return written;
}

size_t slashvibe_mic_audio_extract_left_slots(const int16_t *slot_words,
                                              size_t slot_word_count,
                                              int16_t *mono_samples,
                                              size_t mono_capacity)
{
    if (slot_words == NULL || mono_samples == NULL ||
        (slot_word_count % SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE) != 0u) {
        return 0u;
    }

    size_t sample_count = slot_word_count / SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE;
    if (sample_count > mono_capacity) {
        return 0u;
    }
    for (size_t index = 0u; index < sample_count; ++index) {
        mono_samples[index] = slot_words[index * SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE];
    }
    return sample_count;
}

bool slashvibe_mic_audio_map_uac_stereo(
    const slashvibe_mic_audio_frame_t *frame,
    size_t mono_offset,
    size_t mono_sample_count,
    int16_t *stereo_samples,
    size_t stereo_capacity)
{
    if (frame == NULL || stereo_samples == NULL ||
        mono_sample_count == 0u ||
        mono_sample_count > SLASHVIBE_MIC_AUDIO_UAC_MAX_MONO_SAMPLES ||
        stereo_capacity < mono_sample_count * SLASHVIBE_MIC_AUDIO_UAC_CHANNELS ||
        mono_offset > SLASHVIBE_MIC_AUDIO_MONO_SAMPLES - mono_sample_count) {
        return false;
    }

    for (size_t index = 0u; index < mono_sample_count; ++index) {
        const int16_t sample = frame->samples[mono_offset + index];
        stereo_samples[index * 2u] = sample;
        stereo_samples[index * 2u + 1u] = sample;
    }
    return true;
}

bool slashvibe_mic_audio_frame_matches_route(
    const slashvibe_mic_audio_frame_t *frame,
    uint32_t connection_epoch,
    uint32_t route_generation)
{
    return frame != NULL && connection_epoch != 0u && route_generation != 0u &&
           frame->connection_epoch == connection_epoch &&
           frame->route_generation == route_generation;
}
