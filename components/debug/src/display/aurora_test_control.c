#include "aurora_test_control.h"

#ifndef SLASHVIBE_AURORA_TEST
#define SLASHVIBE_AURORA_TEST 0
#endif

#if SLASHVIBE_AURORA_TEST

#include <math.h>
#include <stdint.h>

#include "esp_log.h"

#include "aurora.h"
#include "display_runtime_animation.h"

enum {
    AURORA_STYLE_PERIOD_MS = 9000,
    AURORA_WAKE_PERIOD_MS = 5000,
};

static const char *TAG = "aurora_test";

static bool s_aurora_auto_cycle = false;
static bool s_aurora_timer_initialized;
static float s_aurora_amplitude_scale = 1.0f;
static bool s_aurora_audio_enabled = true;
static bool s_aurora_audio_level_override;
static float s_aurora_audio_level_override_value;
static uint32_t s_aurora_last_style_ms;
static uint32_t s_aurora_last_layout_ms;
static uint32_t s_aurora_last_wake_ms;
static bool s_aurora_voice_open = false;

static float aurora_test_clampf(float value, float min_value, float max_value)
{
    if(value < min_value) {
        return min_value;
    }
    if(value > max_value) {
        return max_value;
    }
    return value;
}

void aurora_test_create_overlay(lv_obj_t *screen)
{
    aurora_create(screen);

    AuroraAudioMap audio_map = {
        .amp = 1.10f,
        .bright = 0.55f,
        .speed = 0.32f,
        .hue_deg = 6.0f,
        .attack = 0.70f,
        .release = 0.12f,
        .gain = 1.0f,
    };
    aurora_set_audio_map(&audio_map);
    s_aurora_audio_enabled = true;
    aurora_enable_audio(true);
}

bool aurora_test_auto_cycle_enabled(void)
{
    return s_aurora_auto_cycle;
}

void aurora_test_set_auto_cycle(bool enabled)
{
    uint32_t now = lv_tick_get();
    s_aurora_auto_cycle = enabled;
    s_aurora_last_style_ms = now;
    s_aurora_last_layout_ms = now;
}

void aurora_test_note_manual_control(void)
{
    s_aurora_auto_cycle = false;
    s_aurora_last_style_ms = lv_tick_get();
    s_aurora_last_layout_ms = s_aurora_last_style_ms;
}

void aurora_test_set_wake_active(bool active)
{
    s_aurora_voice_open = active;
    s_aurora_last_wake_ms = lv_tick_get();
    aurora_set_wake_active(active);
}

void aurora_test_set_amplitude_scale(float scale)
{
    s_aurora_amplitude_scale = aurora_test_clampf(scale, 0.1f, 3.0f);
}

float aurora_test_get_amplitude_scale(void)
{
    return s_aurora_amplitude_scale;
}

void aurora_test_set_audio_enabled(bool enabled)
{
    s_aurora_audio_enabled = enabled;
    aurora_enable_audio(enabled);
}

bool aurora_test_audio_enabled(void)
{
    return s_aurora_audio_enabled;
}

void aurora_test_set_audio_level_override(bool enabled, float level)
{
    s_aurora_audio_level_override = enabled;
    s_aurora_audio_level_override_value = aurora_test_clampf(level, 0.0f, 1.0f);
}

bool aurora_test_audio_level_override_enabled(void)
{
    return s_aurora_audio_level_override;
}

float aurora_test_get_audio_level_override(void)
{
    return s_aurora_audio_level_override_value;
}

static uint32_t aurora_noise_u32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

static float aurora_noise01(uint32_t x)
{
    return (float)(aurora_noise_u32(x) & 0xffffU) * (1.0f / 65535.0f);
}

static float aurora_simulated_level(uint32_t now_ms)
{
    float t = (float)now_ms * 0.001f;
    uint32_t phrase_ms = now_ms % 6400U;
    float phrase = 0.0f;

    if(phrase_ms < 4300U) {
        if(phrase_ms < 350U) {
            phrase = (float)phrase_ms / 350.0f;
        } else if(phrase_ms < 3100U) {
            phrase = 1.0f;
        } else {
            phrase = 1.0f - ((float)(phrase_ms - 3100U) / 1200.0f);
        }
    }

    uint32_t slot = now_ms / 120U;
    float local = (float)(now_ms % 120U) * (1.0f / 120.0f);
    float attack = aurora_test_clampf(local * 4.0f, 0.0f, 1.0f);
    float decay = 1.0f - 0.58f * aurora_test_clampf((local - 0.25f) * 1.333f, 0.0f, 1.0f);
    float syllable_shape = attack * decay;
    float syllable = (0.42f + 0.58f * aurora_noise01(slot)) * syllable_shape;
    float next = 0.28f + 0.72f * aurora_noise01(slot + 19U);
    float shimmer = 0.5f + 0.5f * sinf(t * 21.0f + 2.0f * next);
    float breath = 0.5f + 0.5f * sinf(t * 0.85f);
    float level = 0.06f + 0.10f * breath + phrase * (0.42f + 0.46f * syllable + 0.16f * shimmer);

    return aurora_test_clampf(level, 0.0f, 1.0f);
}

void aurora_test_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    uint32_t now = lv_tick_get();
    if(!s_aurora_timer_initialized) {
        s_aurora_timer_initialized = true;
        s_aurora_last_style_ms = now;
        s_aurora_last_layout_ms = now;
        s_aurora_last_wake_ms = now;
        s_aurora_voice_open = false;
        aurora_set_wake_active(false);
    }

    if(!display_runtime_overlay_animation_allowed()) {
        s_aurora_last_style_ms = now;
        s_aurora_last_layout_ms = now;
        s_aurora_last_wake_ms = now;
        return;
    }

    if(s_aurora_auto_cycle && (uint32_t)(now - s_aurora_last_style_ms) >= AURORA_STYLE_PERIOD_MS) {
        aurora_cycle_preset(+1);
        s_aurora_last_style_ms = now;
        ESP_LOGI(TAG, "Aurora preset: %s", aurora_preset_name(aurora_get_preset()));
    }

    if(s_aurora_auto_cycle && (uint32_t)(now - s_aurora_last_wake_ms) >= AURORA_WAKE_PERIOD_MS) {
        s_aurora_voice_open = !s_aurora_voice_open;
        s_aurora_last_wake_ms = now;
        aurora_set_wake_active(s_aurora_voice_open);
    }

    float level = s_aurora_audio_level_override ?
        s_aurora_audio_level_override_value : aurora_simulated_level(now);
    float speech_amp = s_aurora_audio_enabled ? level : 0.0f;
    float t = (float)now * 0.001f;
    float manual_amp = 1.08f
        + 0.24f * sinf(t * 0.42f)
        + 0.12f * sinf(t * 0.17f + 1.2f)
        + 0.62f * speech_amp;
    aurora_set_amplitude(aurora_test_clampf(manual_amp * s_aurora_amplitude_scale, 0.1f, 3.0f));
    if(s_aurora_audio_enabled) {
        aurora_set_audio_level(level);
    } else {
        aurora_enable_audio(false);
    }
    aurora_tick(now);
}

#endif
