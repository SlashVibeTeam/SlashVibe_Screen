#ifndef AURORA_H
#define AURORA_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "lvgl.h"

/*
 * Real-time aurora (northern lights) renderer for LVGL.
 *
 * The effect is drawn into a low-resolution work buffer, upscaled to an
 * ARGB8888 overlay canvas so the BSP display mapping stays in charge while
 * app UI below remains visible outside the aurora.
 * The algorithm is tuned to run without a GPU on targets such as the ESP32-P4.
 *
 * Design notes:
 *  - The aurora is modelled as a small number of additive vertical "curtains".
 *  - Each curtain has a horizontal ridge line produced by a cheap 1D sum-of-
 *    sines noise evaluated once per screen column (O(width)), not per pixel.
 *  - The per-pixel inner loop only touches the vertical band around each
 *    curtain and reduces to a falloff-LUT lookup times a curtain colour.
 *  - Compact overlay layouts clear to transparent each frame; only fullscreen
 *    mode draws an opaque sky background.
 *
 * Several named style presets ship in aurora.c. On top of any preset the
 * amplitude (sway height), speed (drift), and colour hue can be adjusted live.
 */

/* This is an engineering demonstration engine. Objects, animation parameters, and complete state interfaces are all called by the same UI task.
 * The pixel work buffer is held by the engine. The official Dashboard recording effects are processed by the application's own components. */

/* Lifecycle -------------------------------------------------------------- */
void aurora_create(lv_obj_t * parent);
void aurora_tick(uint32_t now_ms);
bool aurora_smoke_check(void);
bool aurora_is_ready(void);
void aurora_force_hidden(uint32_t now_ms);

/* Presets ---------------------------------------------------------------- */
int          aurora_preset_count(void);
const char * aurora_preset_name(int index);
int          aurora_get_preset(void);
void         aurora_set_preset(int index);   /* clamps to valid range  */
void         aurora_cycle_preset(int dir);    /* dir = +1 / -1, wraps   */

/* Layout — where the aurora sits on the panel (orthogonal to colour preset).
 * 0 = fullscreen sky, 1 = bottom-up glow, 2 = small low-centre voice band. */
int          aurora_layout_count(void);
const char * aurora_layout_name(int index);
int          aurora_get_layout(void);
void         aurora_set_layout(int index);    /* clamps to valid range  */
void         aurora_cycle_layout(int dir);     /* dir = +1 / -1, wraps   */

/* Live controls (applied on top of the active preset) -------------------- */
/* Amplitude scale of the vertical sway. 1.0 = preset default. */
void  aurora_set_amplitude(float scale);
void  aurora_adjust_amplitude(float delta);
float aurora_get_amplitude(void);

/* Drift speed scale. 1.0 = preset default, 0.0 freezes the motion. */
void  aurora_set_speed(float scale);
void  aurora_adjust_speed(float delta);
float aurora_get_speed(void);

/* Hue rotation applied to every curtain colour, in degrees (wraps). */
void  aurora_set_hue_shift(float degrees);
void  aurora_adjust_hue(float delta_degrees);
float aurora_get_hue_shift(void);

/* Manual brightness trim. 1.0 = preset default. */
void  aurora_set_brightness(float scale);
void  aurora_adjust_brightness(float delta);
float aurora_get_brightness(void);

/* Background surface tuning.
 * DARK keeps additive glow for dark pages.
 * LIGHT uses transparent color-over blending so the aurora stays visible on
 * light business screens without adding a black mask. */
typedef enum {
    AURORA_SURFACE_DARK = 0,
    AURORA_SURFACE_LIGHT = 1,
} AuroraSurfaceMode;

void aurora_set_surface_mode(AuroraSurfaceMode mode);
AuroraSurfaceMode aurora_get_surface_mode(void);
const char *aurora_surface_mode_name(AuroraSurfaceMode mode);

/* Siri-style wake overlay. The target toggles immediately; the renderer eases
 * the visible amount so the aurora expands from and collapses into the centre. */
void  aurora_set_wake_active(bool active);
bool  aurora_wake_active(void);
float aurora_get_wake_amount(void);

/* Audio-reactive layer ---------------------------------------------------- */
/*
 * Feed the instantaneous audio level in [0,1] (e.g. mic RMS) once per frame.
 * Internally an attack/release envelope smooths it into a "loudness" that
 * drives the mapped parameters — the Siri-style fast-rise / slow-fall feel.
 * Embedded targets call this with real I2S/ADC mic RMS; the simulator can
 * source it from SDL2 audio capture (with a synthetic fallback).
 */
void  aurora_set_audio_level(float level01);

/* How loudness maps onto each visual parameter. Each weight is the amount the
 * parameter moves at full loudness; 0 disables that parameter's reaction.
 * Defaults give the requested amplitude+brightness-led Siri look. */
typedef struct {
    float amp;        /* extra amplitude factor at full loudness (e.g. 1.4) */
    float bright;     /* extra brightness factor at full loudness (e.g. 1.2)*/
    float speed;      /* extra speed factor at full loudness (e.g. 0.8)     */
    float hue_deg;    /* hue swing in degrees at full loudness (e.g. 40)    */
    float attack;     /* envelope rise smoothing 0..1 (higher = snappier)   */
    float release;    /* envelope fall smoothing 0..1 (lower = longer tail) */
    float gain;       /* input gain applied before the envelope            */
} AuroraAudioMap;

void  aurora_set_audio_map(const AuroraAudioMap * map);
void  aurora_get_audio_map(AuroraAudioMap * out);
void  aurora_enable_audio(bool enable);   /* off => factors relax to 1.0    */
bool  aurora_audio_enabled(void);
float aurora_get_audio_envelope(void);    /* current smoothed loudness 0..1 */

/* Runtime diagnostics ---------------------------------------------------- */
typedef struct {
    uint16_t display_w;
    uint16_t display_h;
    uint16_t render_w;
    uint16_t render_h;
    uint32_t fps_x100;
    uint32_t frame_ms;
    uint32_t render_ms;
    uint32_t upscale_ms;
    uint32_t blit_ms;
    esp_err_t blit_ret;
    esp_err_t upscale_ret;
    bool dummy_draw;
    bool ppa_ready;
    bool skipped;
    uint8_t upscale_mode; /* 0=CPU, 1=PPA SRM, 2=hidden skip */
    uint16_t update_x;
    uint16_t update_y;
    uint16_t update_w;
    uint16_t update_h;
    bool wake_active;
    uint8_t wake_amount; /* 0..255 eased visible amount */
    bool dummy_supported;
    uint32_t dummy_attempts;
    esp_err_t dummy_start_ret;
    uint16_t dummy_fb_w;
    uint16_t dummy_fb_h;
    uint32_t dummy_fb_bytes;
    uint8_t dummy_color_bytes;
} AuroraPerfStatus;

void aurora_get_perf_status(AuroraPerfStatus * out);

#endif /* AURORA_H */
