#include "feedback_internal.h"
#include "sv_settings_values.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>
#include <string.h>

static const char *TAG = "sound_tones";

typedef struct {
    uint16_t frequency_hz;
    uint16_t duration_ms;
    uint16_t gap_after_ms;
} audio_diag_tone_t;

typedef struct {
    const audio_diag_tone_t *tones;
    size_t tone_count;
} audio_diag_startup_preset_definition_t;

static const audio_diag_tone_t s_startup_rise_tones[] = {
    {392, 70, 28},
    {523, 85, 24},
    {659, 100, 20},
    {784, 150, 0},
};

static const audio_diag_tone_t s_startup_signal_tones[] = {
    {784, 60, 42},
    {988, 60, 42},
    {784, 60, 42},
    {1175, 130, 0},
};

static const audio_diag_tone_t s_startup_bloom_tones[] = {
    {523, 105, 30},
    {659, 120, 24},
    {784, 145, 18},
    {1047, 190, 0},
};

#define AUDIO_DIAG_ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))

static const audio_diag_startup_preset_definition_t s_startup_presets[] = {
    [BOARD_AUDIO_DIAG_STARTUP_PRESET_RISE] = {
        .tones = s_startup_rise_tones,
        .tone_count = AUDIO_DIAG_ARRAY_SIZE(s_startup_rise_tones),
    },
    [BOARD_AUDIO_DIAG_STARTUP_PRESET_SIGNAL] = {
        .tones = s_startup_signal_tones,
        .tone_count = AUDIO_DIAG_ARRAY_SIZE(s_startup_signal_tones),
    },
    [BOARD_AUDIO_DIAG_STARTUP_PRESET_BLOOM] = {
        .tones = s_startup_bloom_tones,
        .tone_count = AUDIO_DIAG_ARRAY_SIZE(s_startup_bloom_tones),
    },
};

_Static_assert(AUDIO_DIAG_ARRAY_SIZE(s_startup_presets) == BOARD_AUDIO_DIAG_STARTUP_PRESET_COUNT,
               "startup preset table must match public preset enum");
_Static_assert((int)BOARD_AUDIO_DIAG_STARTUP_PRESET_COUNT ==
                   SV_SETTINGS_STARTUP_PRESET_COUNT,
               "settings and audio runtime must share startup preset count");

size_t board_audio_diag_startup_preset_count(void)
{
    return AUDIO_DIAG_ARRAY_SIZE(s_startup_presets);
}

static void board_audio_diag_note(int frequency_hz, int duration_ms)
{
    if (frequency_hz <= 0 || duration_ms <= 0 || audio_diag_should_abort()) {
        return;
    }

    int16_t samples[AUDIO_DIAG_CHUNK_FRAMES * AUDIO_DIAG_CHANNELS];
    const int total_frames = (AUDIO_DIAG_SAMPLE_RATE * duration_ms) / 1000;
    int generated = 0;
    esp_err_t result = ESP_OK;
    float phase = 0.0f;
    const float phase_step = 2.0f * (float)M_PI * (float)frequency_hz / (float)AUDIO_DIAG_SAMPLE_RATE;

    while (generated < total_frames) {
        if(audio_diag_should_abort()) break;
        int frames = total_frames - generated;
        if (frames > AUDIO_DIAG_CHUNK_FRAMES) {
            frames = AUDIO_DIAG_CHUNK_FRAMES;
        }

        for (int i = 0; i < frames; ++i) {
            int16_t sample = (int16_t)(sinf(phase) * (float)AUDIO_DIAG_AMPLITUDE);
            samples[i * 2] = sample;
            samples[i * 2 + 1] = sample;
            phase += phase_step;
            if (phase > 2.0f * (float)M_PI) {
                phase -= 2.0f * (float)M_PI;
            }
        }

        result = audio_diag_write_samples(samples, frames * AUDIO_DIAG_CHANNELS * sizeof(samples[0]));
        if(result != ESP_OK) break;
        generated += frames;
    }

    memset(samples, 0, sizeof(samples));
    esp_err_t silence_result = audio_diag_write_samples(samples, sizeof(samples));
    if(result == ESP_OK) result = silence_result;
    if(result != ESP_OK) ESP_LOGW(TAG, "tone write failed: %s", esp_err_to_name(result));
}

static bool audio_diag_gap(int duration_ms)
{
    while(duration_ms > 0) {
        if(audio_diag_should_abort()) return false;
        int step_ms = duration_ms > 10 ? 10 : duration_ms;
        vTaskDelay(pdMS_TO_TICKS(step_ms));
        duration_ms -= step_ms;
    }
    return !audio_diag_should_abort();
}

static void audio_diag_play_startup_preset(void)
{
    const audio_diag_startup_preset_definition_t *preset = &s_startup_presets[board_audio_diag_startup_preset_get()];
    for(size_t i = 0; i < preset->tone_count; ++i) {
        if(audio_diag_should_abort()) return;
        const audio_diag_tone_t *tone = &preset->tones[i];
        board_audio_diag_note(tone->frequency_hz, tone->duration_ms);
        if(tone->gap_after_ms > 0 && !audio_diag_gap(tone->gap_after_ms)) {
            return;
        }
    }
}

void board_audio_diag_play_locked(board_audio_diag_code_t code)
{
    if(audio_diag_should_abort() ||
       (code == BOARD_AUDIO_DIAG_BOOT && !board_audio_diag_startup_enabled())) {
        return;
    }
    if (board_audio_diag_start() != ESP_OK) {
        return;
    }

    switch (code) {
    case BOARD_AUDIO_DIAG_BOOT:
        audio_diag_play_startup_preset();
        break;
    case BOARD_AUDIO_DIAG_USB_READY:
        board_audio_diag_note(880, 50);
        audio_diag_gap(80);
        board_audio_diag_note(880, 50);
        break;
    case BOARD_AUDIO_DIAG_LCD_BEGIN:
        board_audio_diag_note(440, 100);
        break;
    case BOARD_AUDIO_DIAG_LCD_RETURNED:
        board_audio_diag_note(660, 50);
        audio_diag_gap(70);
        board_audio_diag_note(660, 50);
        audio_diag_gap(70);
        board_audio_diag_note(660, 50);
        break;
    case BOARD_AUDIO_DIAG_PATTERN_SUBMITTED:
        board_audio_diag_note(1047, 60);
        audio_diag_gap(60);
        board_audio_diag_note(1319, 80);
        break;
    case BOARD_AUDIO_DIAG_ERROR:
    default:
        board_audio_diag_note(220, 120);
        audio_diag_gap(100);
        board_audio_diag_note(220, 120);
        break;
    }

    audio_diag_speaker_finish(false);
}
