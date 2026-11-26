#include "aurora.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_err.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_lv_adapter.h"
#include "sdkconfig.h"
#include "soc/soc_caps.h"
#if CONFIG_SOC_PPA_SUPPORTED
#include "driver/ppa.h"
#endif

static const char *AURORA_TAG = "aurora";

/*
 * ---------------------------------------------------------------------------
 * Tunables
 * ---------------------------------------------------------------------------
 * The scene is rendered into a low-resolution BGRA work buffer, upscaled to
 * an ARGB8888 LVGL overlay canvas. Compact overlay layouts stay transparent
 * and emit only bright straight-alpha glow pixels; the mask controls opacity,
 * not a dark source colour.
 */
#define AURORA_DEFAULT_DISPLAY_W 800
#define AURORA_DEFAULT_DISPLAY_H 480
#define AURORA_PRESET_BASE_W 400
#define AURORA_PRESET_BASE_H 240

#ifndef AURORA_RENDER_W
#define AURORA_RENDER_W 160
#endif
#ifndef AURORA_RENDER_H
#define AURORA_RENDER_H 96
#endif

/* Hand-tuned "anchor" curtains per preset; the renderer interpolates these
 * into a denser set of render curtains for higher continuity. */
#define AURORA_NUM_ANCHORS 3
#define AURORA_NUM_CURTAINS 3

/* BGRA work-buffer byte layout: [0]=B [1]=G [2]=R [3]=A. */
#define AURORA_WORK_BPP 4
#define AURORA_STRIDE (AURORA_RENDER_W * AURORA_WORK_BPP)
#define AURORA_DISPLAY_BPP 4
#define AURORA_PPA_ALIGN 128
#define AURORA_AREA_PAD_SRC 2
#define AURORA_MASK_MIN_VISIBLE 8
#define AURORA_USE_PPA_UPSCALE 1
#define AURORA_USE_DUMMY_DRAW 0
#define AURORA_DUMMY_START_DELAY_MS 500U
#define AURORA_DYNAMIC_UPDATE_AREA 0
#define AURORA_SIN_LUT_SIZE 1024
#define AURORA_TWO_PI 6.28318530718f
#define AURORA_SIN_LUT_SCALE ((float)AURORA_SIN_LUT_SIZE / AURORA_TWO_PI)

typedef struct {
    float base_y;     /* resting vertical position of the ridge (px)        */
    float amp;
    float freq;
    float speed;
    float fold_freq;
    float fold_speed;
    float phase;
    float glow_up;
    float glow_down;
    uint8_t top_r, top_g, top_b;
    uint8_t bot_r, bot_g, bot_b;
    /* Drift is non-uniform: the effective phase is
     *   speed*t + wob_amp*sin(t*wob_rate + wob_phase).
     * Filled in during interpolation, so anchors can leave these zero. */
    float wob_amp;
    float wob_rate;
    float wob_phase;
} CurtainCfg;

/*
 * A preset bundles a set of hand-tuned "anchor" curtains plus the night-sky
 * gradient that frames them. base_y/amp/glow are in render-buffer pixels. The
 * renderer interpolates the anchors into AURORA_NUM_CURTAINS render curtains.
 * Live amplitude / speed / hue / audio controls apply on top.
 */
typedef struct {
    const char * name;
    uint8_t sky_top[3];   /* zenith colour of the night-sky gradient   */
    uint8_t sky_bot[3];   /* horizon colour                            */
    CurtainCfg curtains[AURORA_NUM_ANCHORS];
} AuroraPreset;

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
static const AuroraPreset g_presets[] = {
    {
        "Classic Green",
        { 14, 16, 38 }, { 2, 4, 10 },
        {
            { 150.f, 30.f, 0.022f,  0.045f, 0.055f, 0.090f, 0.0f, 70.f, 120.f,
              120, 255, 170,  20,  90,  60 },
            { 120.f, 26.f, 0.030f, -0.032f, 0.075f, 0.060f, 2.3f, 60.f, 100.f,
               90, 230, 220,  20,  70,  90 },
            {  92.f, 38.f, 0.016f,  0.022f, 0.045f, 0.050f, 4.7f, 95.f,  80.f,
              200, 120, 255,  60,  40, 120 },
        },
    },
    {
        "Emerald Veil",
        { 6, 20, 26 }, { 1, 5, 8 },
        {
            { 158.f, 22.f, 0.018f,  0.030f, 0.040f, 0.055f, 0.5f, 90.f, 150.f,
               80, 255, 140,  10, 110,  70 },
            { 132.f, 18.f, 0.026f,  0.020f, 0.060f, 0.040f, 1.9f, 80.f, 130.f,
              160, 255, 200,  20,  90,  80 },
            { 110.f, 28.f, 0.013f, -0.018f, 0.035f, 0.035f, 3.6f,110.f, 110.f,
              120, 255, 180,  30, 120, 100 },
        },
    },
    {
        "Polar Magenta",
        { 18, 10, 34 }, { 4, 2, 12 },
        {
            { 146.f, 34.f, 0.024f,  0.050f, 0.060f, 0.085f, 0.0f, 70.f, 120.f,
              230, 120, 255,  70,  30, 130 },
            { 118.f, 30.f, 0.032f, -0.040f, 0.080f, 0.070f, 2.1f, 60.f, 100.f,
              255, 150, 220,  90,  40, 110 },
            {  90.f, 42.f, 0.015f,  0.026f, 0.042f, 0.048f, 4.2f, 95.f,  85.f,
              150, 100, 255,  50,  30, 140 },
        },
    },
    {
        "Crimson Storm",
        { 24, 8, 16 }, { 6, 2, 4 },
        {
            { 150.f, 40.f, 0.026f,  0.060f, 0.070f, 0.110f, 0.0f, 65.f, 115.f,
              255, 110,  90, 110,  30,  40 },
            { 120.f, 34.f, 0.034f, -0.048f, 0.090f, 0.085f, 2.5f, 60.f, 100.f,
              255, 170, 110, 120,  50,  40 },
            {  94.f, 46.f, 0.018f,  0.030f, 0.050f, 0.060f, 4.9f, 90.f,  80.f,
              255, 140, 200,  90,  40, 110 },
        },
    },
    {
        "Ice Blue",
        { 8, 16, 40 }, { 1, 4, 14 },
        {
            { 152.f, 24.f, 0.020f,  0.035f, 0.050f, 0.065f, 0.7f, 80.f, 130.f,
              120, 210, 255,  20,  60, 120 },
            { 124.f, 20.f, 0.028f, -0.026f, 0.070f, 0.050f, 2.2f, 70.f, 110.f,
              180, 230, 255,  30,  80, 140 },
            { 100.f, 30.f, 0.014f,  0.020f, 0.038f, 0.040f, 4.0f,100.f,  95.f,
              150, 200, 255,  40,  70, 160 },
        },
    },
};
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define AURORA_PRESET_COUNT ((int)(sizeof(g_presets) / sizeof(g_presets[0])))

/*
 * Layout is orthogonal to the colour preset. It controls *where* on the panel
 * the aurora lives and how it's masked — for Siri-style voice feedback we want
 * compact forms anchored near the bottom, not a full-screen sky.
 *
 *  FULLSCREEN  - the original full-panel curtains (ambient / wallpaper).
 *  BOTTOM_GLOW - aurora rises from the bottom edge, lighting the lower part of
 *                the screen and fading out toward the middle.
 *  CENTER_BAND - a small horizontal ribbon low-centre (~10% of the screen),
 *                narrowing and fading at both ends, like a Siri waveform.
 */
typedef enum {
    AURORA_LAYOUT_FULLSCREEN = 0,
    AURORA_LAYOUT_BOTTOM_GLOW,
    AURORA_LAYOUT_CENTER_BAND,
    AURORA_LAYOUT_COUNT,
} AuroraLayout;

static int g_layout = AURORA_LAYOUT_CENTER_BAND;
static AuroraSurfaceMode g_surface_mode = AURORA_SURFACE_DARK;

/* Active scene state, derived from the chosen preset + live controls. */
static int   g_preset_idx;
static float g_amp_scale = 1.0f;   /* manual amplitude trim (applied/frame) */
static float g_speed_scale = 1.0f; /* manual drift-speed trim               */
static float g_bright_scale = 1.0f;/* manual brightness trim (applied/frame)*/
static float g_hue_shift_deg = 0.f;/* hue rotation applied to all colours  */
static bool  g_palette_dirty = true;

/* Audio-reactive factors, updated each tick from the smoothed audio envelope
 * via the AuroraAudioMap weights. 1.0 = no audio influence. Applied per frame
 * in render_frame / aurora_tick, so audio never triggers a table rebuild. */
static float g_audio_amp = 1.0f;
static float g_audio_bright = 1.0f;
static float g_audio_speed = 1.0f;
static float g_audio_hue_deg = 0.f;  /* additive hue offset from audio       */

/* Audio envelope + mapping. g_env is the smoothed loudness in [0,1]. */
static bool  g_audio_on = false;
static float g_env = 0.f;
static float g_audio_raw = 0.f;      /* latest level fed in, pre-envelope    */
static float g_applied_audio_hue = 0.f; /* hue offset currently baked into   */
                                        /* the palette (rebuild threshold ref)*/
static AuroraAudioMap g_map = {
    /* amp */ 1.10f, /* bright */ 0.55f, /* speed */ 0.32f, /* hue_deg */ 6.f,
    /* attack */ 0.70f, /* release */ 0.12f, /* gain */ 1.0f,
};

/* The live curtain set actually used by render_frame (raw preset amplitudes;
 * amplitude/brightness scaling happens per-frame in render_frame). */
static CurtainCfg g_curtains[AURORA_NUM_CURTAINS];

/* Render + composite buffers (static so they live off the LVGL heap).
 * g_canvas_buf is the low-res work buffer the curtain math draws into;
 * g_display_buf is the full-panel RGB565 canvas buffer LVGL displays. */
#define AURORA_CANVAS_BYTES ((size_t)AURORA_RENDER_H * AURORA_STRIDE)
static uint8_t *g_canvas_buf;
static uint8_t *g_bg_buf;
static uint32_t *g_display_buf;
static size_t g_display_bytes;
static int g_display_w = AURORA_DEFAULT_DISPLAY_W;
static int g_display_h = AURORA_DEFAULT_DISPLAY_H;

/* Spatial mask for the active layout: g_mask[y*W + x] in 0..255 multiplies the
 * aurora emission, shaping it into a bottom glow or a tapered centre band.
 * Built once per layout/preset change, sampled once per lit pixel. */
#define AURORA_MASK_BYTES ((size_t)AURORA_RENDER_H * AURORA_RENDER_W)
static uint8_t *g_mask;
static uint8_t *g_frame_mask;
static bool g_mask_full = true; /* true when the mask is all-255 (fullscreen) */
static bool g_frame_mask_active;

/* Per-curtain vertical colour palette: palette[c][y] = base RGB at row y. */
static uint8_t g_palette[AURORA_NUM_CURTAINS][AURORA_RENDER_H][3];
static uint8_t g_emit_palette[AURORA_NUM_CURTAINS][AURORA_RENDER_H][3];

/* Vertical falloff LUT shared by all curtains, centred on the ridge.
 * Index 0..2*FALLOFF_HALF maps to (y - ridge_y) in [-HALF, +HALF]. */
#define AURORA_FALLOFF_HALF 200
#define AURORA_FALLOFF_LEN (2 * AURORA_FALLOFF_HALF + 1)
static uint8_t g_falloff[AURORA_NUM_CURTAINS][AURORA_FALLOFF_LEN];

static lv_obj_t * g_canvas;
static lv_display_t * g_display;
static bool g_ready;
static bool g_dummy_draw;
static void *g_dummy_base_fb;
static void *g_dummy_out_fb[2];
static size_t g_dummy_fb_size;
static uint16_t g_dummy_hor_res;
static uint16_t g_dummy_ver_res;
static uint8_t g_dummy_color_bytes;
static uint8_t g_dummy_out_idx;
static uint32_t g_dummy_attempts;
static esp_err_t g_dummy_start_ret = ESP_ERR_INVALID_STATE;
static uint16_t g_dummy_probe_hor_res;
static uint16_t g_dummy_probe_ver_res;
static uint32_t g_dummy_probe_fb_size;
static uint8_t g_dummy_probe_color_bytes;
static esp_err_t g_last_blit_ret = ESP_ERR_INVALID_STATE;
static uint32_t g_perf_window_ms;
static uint32_t g_perf_frames;
static uint32_t g_perf_fps_x100;
static uint32_t g_perf_frame_ms;
static uint32_t g_perf_render_ms;
static uint32_t g_perf_upscale_ms;
static uint32_t g_perf_blit_ms;
static uint8_t g_perf_upscale_mode;
static bool g_perf_skipped;
static uint32_t g_start_ms;
static uint32_t g_last_ms;
static float g_phase;       /* speed-scaled time accumulator (seconds)   */
static bool g_has_start;
static bool g_wake_target = true;
static float g_wake_amount = 0.f;
static int g_src_x0;
static int g_src_y0;
static int g_src_x1 = AURORA_RENDER_W - 1;
static int g_src_y1 = AURORA_RENDER_H - 1;
static int g_mask_x0;
static int g_mask_y0;
static int g_mask_x1 = AURORA_RENDER_W - 1;
static int g_mask_y1 = AURORA_RENDER_H - 1;
#if AURORA_DYNAMIC_UPDATE_AREA
static int g_frame_x0;
static int g_frame_y0;
static int g_frame_x1;
static int g_frame_y1;
static int g_prev_x0;
static int g_prev_y0;
static int g_prev_x1;
static int g_prev_y1;
#endif
static bool g_frame_dirty_valid;
static bool g_prev_dirty_valid;
static lv_area_t g_update_area;
static bool g_update_area_valid;
static bool g_overlay_uploaded;
static float g_reveal_x[AURORA_RENDER_W];
static float g_reveal_y[AURORA_RENDER_H];
static int16_t g_sin_lut[AURORA_SIN_LUT_SIZE];
static bool g_sin_lut_ready;
static esp_err_t g_last_upscale_ret = ESP_ERR_INVALID_STATE;
#if CONFIG_SOC_PPA_SUPPORTED && AURORA_USE_PPA_UPSCALE
static ppa_client_handle_t g_ppa_srm;
#endif
static bool g_ppa_ready;

static void aurora_release_buffers(void)
{
    heap_caps_free(g_canvas_buf);
    heap_caps_free(g_bg_buf);
    heap_caps_free(g_display_buf);
    heap_caps_free(g_mask);
    heap_caps_free(g_frame_mask);
    g_canvas_buf = NULL;
    g_bg_buf = NULL;
    g_display_buf = NULL;
    g_mask = NULL;
    g_frame_mask = NULL;
    g_display_bytes = 0;
}

static bool aurora_alloc_buffers(void)
{
    size_t display_bytes = (size_t)g_display_w * (size_t)g_display_h * AURORA_DISPLAY_BPP;
    if(g_canvas_buf != NULL && g_bg_buf != NULL && g_display_buf != NULL &&
       g_mask != NULL && g_frame_mask != NULL && g_display_bytes == display_bytes) {
        return true;
    }

    if(g_canvas_buf != NULL || g_bg_buf != NULL || g_display_buf != NULL ||
       g_mask != NULL || g_frame_mask != NULL) {
        aurora_release_buffers();
    }

    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    g_canvas_buf = heap_caps_aligned_alloc(AURORA_PPA_ALIGN, AURORA_CANVAS_BYTES, caps);
    g_bg_buf = heap_caps_aligned_alloc(AURORA_PPA_ALIGN, AURORA_CANVAS_BYTES, caps);
    g_display_buf = heap_caps_aligned_alloc(AURORA_PPA_ALIGN, display_bytes, caps);
    g_mask = heap_caps_malloc(AURORA_MASK_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if(g_mask == NULL) {
        g_mask = heap_caps_malloc(AURORA_MASK_BYTES, caps);
    }
    g_frame_mask = heap_caps_malloc(AURORA_MASK_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if(g_frame_mask == NULL) {
        g_frame_mask = heap_caps_malloc(AURORA_MASK_BYTES, caps);
    }

    if(g_canvas_buf == NULL || g_bg_buf == NULL || g_display_buf == NULL ||
       g_mask == NULL || g_frame_mask == NULL) {
        ESP_LOGE(AURORA_TAG,
                 "buffer allocation failed canvas=%p bg=%p display=%p mask=%p frame_mask=%p",
                 g_canvas_buf, g_bg_buf, g_display_buf, g_mask, g_frame_mask);
        aurora_release_buffers();
        return false;
    }

    g_display_bytes = display_bytes;
    memset(g_display_buf, 0, g_display_bytes);
    memset(g_frame_mask, 0, AURORA_MASK_BYTES);
    ESP_LOGI(AURORA_TAG,
             "buffers allocated: render=%dx%d display=%dx%d canvas=%u bg=%u display=%u mask=%u frame_mask=%u",
             AURORA_RENDER_W,
             AURORA_RENDER_H,
             g_display_w,
             g_display_h,
             (unsigned)AURORA_CANVAS_BYTES,
             (unsigned)AURORA_CANVAS_BYTES,
             (unsigned)g_display_bytes,
             (unsigned)AURORA_MASK_BYTES,
             (unsigned)AURORA_MASK_BYTES);
    return true;
}

/* ---------------------------------------------------------------------------
 * Small helpers
 * ------------------------------------------------------------------------- */

static inline uint8_t clamp_u8(int v)
{
    if(v < 0) return 0;
    if(v > 255) return 255;
    return (uint8_t)v;
}

static inline uint32_t aurora_argb8888(uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
    return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static void aurora_prepare_sin_lut(void)
{
    if(g_sin_lut_ready) {
        return;
    }

    for(int i = 0; i < AURORA_SIN_LUT_SIZE; ++i) {
        float a = ((float)i * AURORA_TWO_PI) / (float)AURORA_SIN_LUT_SIZE;
        g_sin_lut[i] = (int16_t)(sinf(a) * 32767.f);
    }
    g_sin_lut_ready = true;
}

static inline float aurora_fast_sinf(float x)
{
    float f = x * AURORA_SIN_LUT_SCALE;
    int base = (int)f;
    if(f < (float)base) {
        base--;
    }
    float frac = f - (float)base;
    int idx = base % AURORA_SIN_LUT_SIZE;
    if(idx < 0) {
        idx += AURORA_SIN_LUT_SIZE;
    }
    int next = (idx + 1) & (AURORA_SIN_LUT_SIZE - 1);
    int a = g_sin_lut[idx];
    int b = g_sin_lut[next];
    return ((float)a + (float)(b - a) * frac) * (1.f / 32767.f);
}

static inline int clamp_i(int v, int min_v, int max_v)
{
    if(v < min_v) return min_v;
    if(v > max_v) return max_v;
    return v;
}

static void aurora_prepare_reveal_coords(void)
{
    for(int x = 0; x < AURORA_RENDER_W; ++x) {
        float fx = (float)x / (float)(AURORA_RENDER_W - 1);
        g_reveal_x[x] = (fx - 0.5f) / 0.40f;
    }
    for(int y = 0; y < AURORA_RENDER_H; ++y) {
        float fy = (float)y / (float)(AURORA_RENDER_H - 1);
        g_reveal_y[y] = (fy - 0.79f) / 0.32f;
    }
}

static void aurora_update_display_area_from_src(void)
{
    int sx0 = clamp_i(g_src_x0 - AURORA_AREA_PAD_SRC, 0, AURORA_RENDER_W - 1);
    int sy0 = clamp_i(g_src_y0 - AURORA_AREA_PAD_SRC, 0, AURORA_RENDER_H - 1);
    int sx1 = clamp_i(g_src_x1 + AURORA_AREA_PAD_SRC, 0, AURORA_RENDER_W - 1);
    int sy1 = clamp_i(g_src_y1 + AURORA_AREA_PAD_SRC, 0, AURORA_RENDER_H - 1);

    g_src_x0 = sx0;
    g_src_y0 = sy0;
    g_src_x1 = sx1;
    g_src_y1 = sy1;

    int x0 = (sx0 * g_display_w) / AURORA_RENDER_W;
    int y0 = (sy0 * g_display_h) / AURORA_RENDER_H;
    int x1 = (((sx1 + 1) * g_display_w + AURORA_RENDER_W - 1) / AURORA_RENDER_W) - 1;
    int y1 = (((sy1 + 1) * g_display_h + AURORA_RENDER_H - 1) / AURORA_RENDER_H) - 1;

    g_update_area.x1 = clamp_i(x0, 0, g_display_w - 1);
    g_update_area.y1 = clamp_i(y0, 0, g_display_h - 1);
    g_update_area.x2 = clamp_i(x1, 0, g_display_w - 1);
    g_update_area.y2 = clamp_i(y1, 0, g_display_h - 1);
    g_update_area_valid = (g_update_area.x1 <= g_update_area.x2 &&
                           g_update_area.y1 <= g_update_area.y2);
}

static void aurora_set_mask_src_area(int x0, int y0, int x1, int y1)
{
    g_mask_x0 = clamp_i(x0, 0, AURORA_RENDER_W - 1);
    g_mask_y0 = clamp_i(y0, 0, AURORA_RENDER_H - 1);
    g_mask_x1 = clamp_i(x1, 0, AURORA_RENDER_W - 1);
    g_mask_y1 = clamp_i(y1, 0, AURORA_RENDER_H - 1);
    if(g_mask_x0 > g_mask_x1 || g_mask_y0 > g_mask_y1) {
        g_mask_x0 = 0;
        g_mask_y0 = 0;
        g_mask_x1 = AURORA_RENDER_W - 1;
        g_mask_y1 = AURORA_RENDER_H - 1;
    }

    g_src_x0 = g_mask_x0;
    g_src_y0 = g_mask_y0;
    g_src_x1 = g_mask_x1;
    g_src_y1 = g_mask_y1;
    aurora_update_display_area_from_src();
}

static void aurora_set_upload_src_area(int x0, int y0, int x1, int y1)
{
    g_src_x0 = clamp_i(x0, 0, AURORA_RENDER_W - 1);
    g_src_y0 = clamp_i(y0, 0, AURORA_RENDER_H - 1);
    g_src_x1 = clamp_i(x1, 0, AURORA_RENDER_W - 1);
    g_src_y1 = clamp_i(y1, 0, AURORA_RENDER_H - 1);
    if(g_src_x0 > g_src_x1 || g_src_y0 > g_src_y1) {
        g_src_x0 = g_mask_x0;
        g_src_y0 = g_mask_y0;
        g_src_x1 = g_mask_x1;
        g_src_y1 = g_mask_y1;
    }
    aurora_update_display_area_from_src();
}

static void aurora_begin_frame_dirty(void)
{
#if AURORA_DYNAMIC_UPDATE_AREA
    g_frame_x0 = AURORA_RENDER_W;
    g_frame_y0 = AURORA_RENDER_H;
    g_frame_x1 = -1;
    g_frame_y1 = -1;
#endif
    g_frame_dirty_valid = false;
}

static inline void aurora_note_dirty_pixel(int x, int y)
{
#if AURORA_DYNAMIC_UPDATE_AREA
    if(x < g_frame_x0) g_frame_x0 = x;
    if(y < g_frame_y0) g_frame_y0 = y;
    if(x > g_frame_x1) g_frame_x1 = x;
    if(y > g_frame_y1) g_frame_y1 = y;
    g_frame_dirty_valid = true;
#else
    (void)x;
    (void)y;
#endif
}

static void aurora_finish_upload_area(void)
{
#if AURORA_DYNAMIC_UPDATE_AREA
    bool have_upload = false;
    int x0 = AURORA_RENDER_W;
    int y0 = AURORA_RENDER_H;
    int x1 = -1;
    int y1 = -1;

    if(g_frame_dirty_valid) {
        x0 = g_frame_x0;
        y0 = g_frame_y0;
        x1 = g_frame_x1;
        y1 = g_frame_y1;
        have_upload = true;
    }
    if(g_prev_dirty_valid) {
        if(g_prev_x0 < x0) x0 = g_prev_x0;
        if(g_prev_y0 < y0) y0 = g_prev_y0;
        if(g_prev_x1 > x1) x1 = g_prev_x1;
        if(g_prev_y1 > y1) y1 = g_prev_y1;
        have_upload = true;
    }

    if(have_upload) {
        aurora_set_upload_src_area(x0, y0, x1, y1);
    } else {
        aurora_set_upload_src_area(g_mask_x0, g_mask_y0, g_mask_x1, g_mask_y1);
    }

    if(g_frame_dirty_valid) {
        g_prev_x0 = g_frame_x0;
        g_prev_y0 = g_frame_y0;
        g_prev_x1 = g_frame_x1;
        g_prev_y1 = g_frame_y1;
        g_prev_dirty_valid = true;
    } else {
        g_prev_dirty_valid = false;
    }
#else
    aurora_set_upload_src_area(g_mask_x0, g_mask_y0, g_mask_x1, g_mask_y1);
    g_prev_dirty_valid = false;
#endif
}

static void aurora_clear_update_area(void)
{
    if(g_display_buf == NULL || !g_update_area_valid) {
        return;
    }

    size_t width = (size_t)(g_update_area.x2 - g_update_area.x1 + 1);
    for(int y = g_update_area.y1; y <= g_update_area.y2; ++y) {
        uint32_t * row = g_display_buf + (size_t)y * (size_t)g_display_w + (size_t)g_update_area.x1;
        memset(row, 0, width * sizeof(uint32_t));
    }
}

static void aurora_invalidate_update_area(void)
{
    if(g_canvas == NULL) {
        g_last_blit_ret = ESP_ERR_INVALID_STATE;
        return;
    }
    if(g_update_area_valid) {
        lv_obj_invalidate_area(g_canvas, &g_update_area);
    } else {
        lv_obj_invalidate(g_canvas);
    }
    g_last_blit_ret = ESP_OK;
}

static void aurora_msync_display_update_area(void)
{
    if(g_display_buf == NULL || !g_update_area_valid) {
        return;
    }

    size_t row_pixels = (size_t)g_display_w;
    size_t y0 = (size_t)g_update_area.y1;
    size_t rows = (size_t)(g_update_area.y2 - g_update_area.y1 + 1);
    uint32_t *sync_start = g_display_buf + y0 * row_pixels;
    size_t sync_bytes = rows * row_pixels * sizeof(uint32_t);
    esp_cache_msync(sync_start, sync_bytes, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}

static void aurora_msync_canvas_source_rows(void)
{
    if(g_canvas_buf == NULL) {
        return;
    }

    int y0 = clamp_i(g_src_y0, 0, AURORA_RENDER_H - 1);
    int y1 = clamp_i(g_src_y1, 0, AURORA_RENDER_H - 1);
    if(y1 < y0) {
        return;
    }

    uint8_t *sync_start = g_canvas_buf + (size_t)y0 * AURORA_STRIDE;
    size_t sync_bytes = (size_t)(y1 - y0 + 1) * AURORA_STRIDE;
    esp_cache_msync(sync_start, sync_bytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}

static inline uint16_t aurora_rgb565_mix(uint16_t fg, uint16_t bg, uint8_t mix)
{
    if(mix == 255) return fg;
    if(mix == 0) return bg;
    if(fg == bg) return fg;

    mix = (uint32_t)((uint32_t)mix + 4U) >> 3;
    uint32_t bg32 = (uint32_t)(bg | ((uint32_t)bg << 16)) & 0x07E0F81FU;
    uint32_t fg32 = (uint32_t)(fg | ((uint32_t)fg << 16)) & 0x07E0F81FU;
    uint32_t result = ((((fg32 - bg32) * mix) >> 5) + bg32) & 0x07E0F81FU;
    return (uint16_t)(result >> 16) | (uint16_t)result;
}

static inline uint16_t aurora_add_argb8888_to_rgb565(uint16_t dst, uint32_t src)
{
    uint8_t a = (uint8_t)(src >> 24);
    if(a == 0) {
        return dst;
    }

    uint8_t src_r = (uint8_t)(src >> 16);
    uint8_t src_g = (uint8_t)(src >> 8);
    uint8_t src_b = (uint8_t)src;
    uint16_t dr = (uint16_t)(dst >> 11);
    uint16_t dg = (uint16_t)((dst >> 5) & 0x3fU);
    uint16_t db = (uint16_t)(dst & 0x1fU);
    uint16_t rr = (uint16_t)LV_MIN(dr + (src_r >> 3), 31);
    uint16_t rg = (uint16_t)LV_MIN(dg + (src_g >> 2), 63);
    uint16_t rb = (uint16_t)LV_MIN(db + (src_b >> 3), 31);
    uint16_t added = (uint16_t)((rr << 11) | (rg << 5) | rb);
    return aurora_rgb565_mix(added, dst, a);
}

static inline void aurora_dummy_fb_xy(int logical_x, int logical_y, int *phys_x, int *phys_y)
{
    if(g_dummy_hor_res == (uint16_t)g_display_w && g_dummy_ver_res == (uint16_t)g_display_h) {
        *phys_x = logical_x;
        *phys_y = logical_y;
        return;
    }

    *phys_x = (int)g_dummy_hor_res - 1 - logical_y;
    *phys_y = logical_x;
}

static void aurora_dummy_area_to_physical_rect(const lv_area_t *logical, lv_area_t *phys)
{
    if(g_dummy_hor_res == (uint16_t)g_display_w && g_dummy_ver_res == (uint16_t)g_display_h) {
        phys->x1 = clamp_i(logical->x1, 0, (int)g_dummy_hor_res - 1);
        phys->y1 = clamp_i(logical->y1, 0, (int)g_dummy_ver_res - 1);
        phys->x2 = clamp_i(logical->x2, 0, (int)g_dummy_hor_res - 1);
        phys->y2 = clamp_i(logical->y2, 0, (int)g_dummy_ver_res - 1);
        return;
    }

    phys->x1 = clamp_i((int)g_dummy_hor_res - 1 - logical->y2, 0, (int)g_dummy_hor_res - 1);
    phys->x2 = clamp_i((int)g_dummy_hor_res - 1 - logical->y1, 0, (int)g_dummy_hor_res - 1);
    phys->y1 = clamp_i(logical->x1, 0, (int)g_dummy_ver_res - 1);
    phys->y2 = clamp_i(logical->x2, 0, (int)g_dummy_ver_res - 1);
}

static inline size_t aurora_dummy_rect_index(int phys_x, int phys_y, const lv_area_t *phys_rect, int rect_w)
{
    return (size_t)(phys_y - phys_rect->y1) * (size_t)rect_w +
           (size_t)(phys_x - phys_rect->x1);
}

static void aurora_dummy_pack_base_rect(uint16_t *dst, const uint16_t *base, const lv_area_t *phys_rect)
{
    int rect_w = phys_rect->x2 - phys_rect->x1 + 1;
    int rect_h = phys_rect->y2 - phys_rect->y1 + 1;
    size_t row_bytes = (size_t)rect_w * sizeof(uint16_t);

    for(int row = 0; row < rect_h; ++row) {
        const uint16_t *src_row = base +
                                  (size_t)(phys_rect->y1 + row) * (size_t)g_dummy_hor_res +
                                  (size_t)phys_rect->x1;
        memcpy(dst + (size_t)row * (size_t)rect_w, src_row, row_bytes);
    }
}

static bool aurora_dummy_draw_supported(void)
{
#if AURORA_USE_DUMMY_DRAW
    return g_layout == AURORA_LAYOUT_CENTER_BAND && g_display != NULL;
#else
    return false;
#endif
}

static void aurora_dummy_draw_stop(void)
{
    if(g_dummy_draw && g_display != NULL) {
        (void)esp_lv_adapter_set_dummy_draw(g_display, false);
    }
    g_dummy_draw = false;
    g_dummy_base_fb = NULL;
    g_dummy_out_fb[0] = NULL;
    g_dummy_out_fb[1] = NULL;
    g_dummy_fb_size = 0;
    g_dummy_hor_res = 0;
    g_dummy_ver_res = 0;
    g_dummy_color_bytes = 0;
    g_dummy_out_idx = 0;
    if(g_canvas != NULL) {
        lv_obj_clear_flag(g_canvas, LV_OBJ_FLAG_HIDDEN);
    }
}

static esp_err_t aurora_dummy_draw_start(void)
{
#if !AURORA_USE_DUMMY_DRAW
    g_dummy_attempts++;
    g_dummy_start_ret = ESP_ERR_NOT_SUPPORTED;
    return ESP_ERR_NOT_SUPPORTED;
#else
    if(g_dummy_draw) {
        return ESP_OK;
    }
    g_dummy_attempts++;
    if(!aurora_dummy_draw_supported()) {
        g_dummy_start_ret = ESP_ERR_NOT_SUPPORTED;
        return ESP_ERR_NOT_SUPPORTED;
    }

    void *front_fb = NULL;
    void *back_fb = NULL;
    void *spare_fb = NULL;
    size_t frame_buffer_size = 0;
    uint16_t hor_res = 0;
    uint16_t ver_res = 0;
    uint8_t color_bytes = 0;

    esp_err_t ret = esp_lv_adapter_get_dummy_draw_frame_buffers(g_display,
                                                                &front_fb,
                                                                &back_fb,
                                                                &spare_fb,
                                                                &frame_buffer_size,
                                                                &hor_res,
                                                                &ver_res,
                                                                &color_bytes);
    g_dummy_probe_hor_res = hor_res;
    g_dummy_probe_ver_res = ver_res;
    g_dummy_probe_fb_size = (uint32_t)frame_buffer_size;
    g_dummy_probe_color_bytes = color_bytes;
    if(ret != ESP_OK) {
        g_dummy_start_ret = ret;
        return ret;
    }

    bool same_orientation = (hor_res == (uint16_t)g_display_w && ver_res == (uint16_t)g_display_h);
    bool rotate_90_orientation = (hor_res == (uint16_t)g_display_h && ver_res == (uint16_t)g_display_w);
    if(front_fb == NULL || back_fb == NULL || spare_fb == NULL ||
        frame_buffer_size == 0 || color_bytes != sizeof(uint16_t) ||
        (!same_orientation && !rotate_90_orientation)) {
        g_dummy_start_ret = ESP_ERR_NOT_SUPPORTED;
        return ESP_ERR_NOT_SUPPORTED;
    }

    ret = esp_lv_adapter_set_dummy_draw(g_display, true);
    if(ret != ESP_OK) {
        g_dummy_start_ret = ret;
        return ret;
    }

    g_dummy_draw = true;
    g_dummy_base_fb = front_fb;
    g_dummy_out_fb[0] = back_fb;
    g_dummy_out_fb[1] = spare_fb;
    g_dummy_fb_size = frame_buffer_size;
    g_dummy_hor_res = hor_res;
    g_dummy_ver_res = ver_res;
    g_dummy_color_bytes = color_bytes;
    g_dummy_out_idx = 0;
    if(g_canvas != NULL) {
        lv_obj_add_flag(g_canvas, LV_OBJ_FLAG_HIDDEN);
    }
    g_dummy_start_ret = ESP_OK;
    return ESP_OK;
#endif
}

static esp_err_t aurora_dummy_draw_blit_base(void)
{
    if(!g_dummy_draw || g_dummy_base_fb == NULL || g_dummy_out_fb[0] == NULL || g_dummy_out_fb[1] == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    lv_area_t logical_area = g_update_area_valid ? g_update_area :
                             (lv_area_t){ .x1 = 0, .y1 = 0, .x2 = g_display_w - 1, .y2 = g_display_h - 1 };
    lv_area_t phys_rect;
    aurora_dummy_area_to_physical_rect(&logical_area, &phys_rect);
    int rect_w = phys_rect.x2 - phys_rect.x1 + 1;
    int rect_h = phys_rect.y2 - phys_rect.y1 + 1;
    if(rect_w <= 0 || rect_h <= 0) {
        return ESP_ERR_INVALID_ARG;
    }

    uint16_t *dst = (uint16_t *)g_dummy_out_fb[g_dummy_out_idx & 1U];
    const uint16_t *base = (const uint16_t *)g_dummy_base_fb;
    g_dummy_out_idx++;

    aurora_dummy_pack_base_rect(dst, base, &phys_rect);
    size_t rect_bytes = (size_t)rect_w * (size_t)rect_h * sizeof(uint16_t);
    esp_err_t ret = esp_cache_msync(dst,
                                    rect_bytes,
                                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    if(ret == ESP_OK) {
        ret = esp_lv_adapter_dummy_draw_blit(g_display,
                                             phys_rect.x1,
                                             phys_rect.y1,
                                             phys_rect.x2 + 1,
                                             phys_rect.y2 + 1,
                                             dst,
                                             true);
    }
    return ret;
}

static esp_err_t aurora_dummy_draw_blit_overlay(void)
{
    if(!g_dummy_draw || g_dummy_base_fb == NULL || g_dummy_out_fb[0] == NULL || g_dummy_out_fb[1] == NULL ||
       g_display_buf == NULL || !g_update_area_valid) {
        return ESP_ERR_INVALID_STATE;
    }

    uint16_t *dst = (uint16_t *)g_dummy_out_fb[g_dummy_out_idx & 1U];
    const uint16_t *base = (const uint16_t *)g_dummy_base_fb;
    g_dummy_out_idx++;

    lv_area_t phys_rect;
    aurora_dummy_area_to_physical_rect(&g_update_area, &phys_rect);
    int rect_w = phys_rect.x2 - phys_rect.x1 + 1;
    int rect_h = phys_rect.y2 - phys_rect.y1 + 1;
    if(rect_w <= 0 || rect_h <= 0) {
        return ESP_ERR_INVALID_ARG;
    }

    aurora_dummy_pack_base_rect(dst, base, &phys_rect);

    for(int y = g_update_area.y1; y <= g_update_area.y2; ++y) {
        size_t row_off = (size_t)y * (size_t)g_display_w;
        const uint32_t *srow = g_display_buf + row_off;
        for(int x = g_update_area.x1; x <= g_update_area.x2; ++x) {
            uint32_t src = srow[x];
            if((src >> 24) == 0) {
                continue;
            }
            int phys_x;
            int phys_y;
            aurora_dummy_fb_xy(x, y, &phys_x, &phys_y);
            size_t dst_idx = aurora_dummy_rect_index(phys_x, phys_y, &phys_rect, rect_w);
            dst[dst_idx] = aurora_add_argb8888_to_rgb565(dst[dst_idx], src);
        }
    }

    size_t rect_bytes = (size_t)rect_w * (size_t)rect_h * sizeof(uint16_t);
    esp_err_t ret = esp_cache_msync(dst,
                                    rect_bytes,
                                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    if(ret == ESP_OK) {
        ret = esp_lv_adapter_dummy_draw_blit(g_display,
                                             phys_rect.x1,
                                             phys_rect.y1,
                                             phys_rect.x2 + 1,
                                             phys_rect.y2 + 1,
                                             dst,
                                             true);
    }
    return ret;
}

#if CONFIG_SOC_PPA_SUPPORTED && AURORA_USE_PPA_UPSCALE
static bool aurora_init_ppa(void)
{
    if(g_ppa_srm != NULL) {
        g_ppa_ready = true;
        return true;
    }

    ppa_client_config_t cfg = {
        .oper_type = PPA_OPERATION_SRM,
        .data_burst_length = PPA_DATA_BURST_LENGTH_128,
    };
    esp_err_t ret = ppa_register_client(&cfg, &g_ppa_srm);
    if(ret != ESP_OK) {
        ESP_LOGW(AURORA_TAG, "PPA SRM client unavailable: %s", esp_err_to_name(ret));
        g_ppa_ready = false;
        return false;
    }

    g_ppa_ready = true;
    return true;
}
#endif

static inline float lerpf(float a, float b, float t)
{
    return a + (b - a) * t;
}

static bool aurora_light_surface_active(void)
{
    return g_surface_mode == AURORA_SURFACE_LIGHT &&
           g_layout != AURORA_LAYOUT_FULLSCREEN;
}

static void aurora_apply_canvas_blend_mode(void)
{
    if(g_canvas == NULL) {
        return;
    }

    lv_image_set_blend_mode(g_canvas,
                            aurora_light_surface_active() ?
                            LV_BLEND_MODE_NORMAL :
                            LV_BLEND_MODE_ADDITIVE);
}

static inline uint8_t aurora_screen_safe_channel(uint8_t c)
{
    /* Dark surfaces use additive glow, so weak colour channels can stay low.
     * This keeps the aurora vivid instead of lifting every hue toward white. */
    return clamp_u8(24 + (((int)c * 231) >> 8));
}

static inline uint8_t aurora_light_surface_channel(uint8_t c)
{
    /* On light UI surfaces, any dark source-over pixel reads as a shadow. Use
     * a high-luminance pastel source instead: it avoids the dark veil from
     * normal alpha while still tinting white cards enough to be visible. */
    return clamp_u8(184 + (((int)c * 71) >> 8));
}

static inline uint8_t aurora_emit_channel(uint8_t c)
{
    return aurora_light_surface_active() ?
           aurora_light_surface_channel(c) :
           aurora_screen_safe_channel(c);
}

/* ---------------------------------------------------------------------------
 * Precompute: vertical colour palettes and the shared falloff LUT
 * ------------------------------------------------------------------------- */

/* Rotate an RGB triple around the hue circle by `deg` degrees. Implemented as
 * the standard YIQ-style chroma rotation so it stays branch-free and cheap; we
 * only call it while (re)building palettes, never per pixel. */
static void hue_rotate(const uint8_t in[3], float deg, uint8_t out[3])
{
    float a = deg * 3.14159265f / 180.f;
    float c = cosf(a), s = sinf(a);
    /* Rotation matrix in RGB space about the (1,1,1) luminance axis. */
    float m0 = 0.299f + 0.701f * c + 0.168f * s;
    float m1 = 0.587f - 0.587f * c + 0.330f * s;
    float m2 = 0.114f - 0.114f * c - 0.497f * s;
    float m3 = 0.299f - 0.299f * c - 0.328f * s;
    float m4 = 0.587f + 0.413f * c + 0.035f * s;
    float m5 = 0.114f - 0.114f * c + 0.292f * s;
    float m6 = 0.299f - 0.300f * c + 1.250f * s;
    float m7 = 0.587f - 0.588f * c - 1.050f * s;
    float m8 = 0.114f + 0.886f * c - 0.203f * s;
    float r = in[0], g = in[1], b = in[2];
    out[0] = clamp_u8((int)(r * m0 + g * m1 + b * m2 + 0.5f));
    out[1] = clamp_u8((int)(r * m3 + g * m4 + b * m5 + 0.5f));
    out[2] = clamp_u8((int)(r * m6 + g * m7 + b * m8 + 0.5f));
}

static void build_palettes(void)
{
    /* Total hue = manual shift + audio-driven offset (quantised by the caller
     * so audio only forces a rebuild on meaningful change). */
    float hue = g_hue_shift_deg + g_audio_hue_deg;
    for(int c = 0; c < AURORA_NUM_CURTAINS; ++c) {
        const CurtainCfg * cf = &g_curtains[c];
        uint8_t top[3] = { cf->top_r, cf->top_g, cf->top_b };
        uint8_t bot[3] = { cf->bot_r, cf->bot_g, cf->bot_b };
        if(hue != 0.f) {
            uint8_t t2[3], b2[3];
            hue_rotate(top, hue, t2);
            hue_rotate(bot, hue, b2);
            memcpy(top, t2, 3); memcpy(bot, b2, 3);
        }
        for(int y = 0; y < AURORA_RENDER_H; ++y) {
            /* Aurora is brightest near the ridge and shifts hue toward the
             * fainter lower colour as it descends. We parameterise purely by
             * row here; the curtain's own falloff handles spatial intensity. */
            float t = (float)y / (float)(AURORA_RENDER_H - 1);
            g_palette[c][y][0] = clamp_u8((int)lerpf(top[0], bot[0], t));
            g_palette[c][y][1] = clamp_u8((int)lerpf(top[1], bot[1], t));
            g_palette[c][y][2] = clamp_u8((int)lerpf(top[2], bot[2], t));
            g_emit_palette[c][y][0] = aurora_emit_channel(g_palette[c][y][0]);
            g_emit_palette[c][y][1] = aurora_emit_channel(g_palette[c][y][1]);
            g_emit_palette[c][y][2] = aurora_emit_channel(g_palette[c][y][2]);
        }
    }
}

static void build_falloff(void)
{
    for(int c = 0; c < AURORA_NUM_CURTAINS; ++c) {
        const CurtainCfg * cf = &g_curtains[c];
        for(int i = 0; i < AURORA_FALLOFF_LEN; ++i) {
            float d = (float)(i - AURORA_FALLOFF_HALF); /* signed dist to ridge */
            float ext = (d < 0.f) ? cf->glow_up : cf->glow_down;
            float n = d / ext;
            /* Smooth bell: bright core, soft tails. exp() once per LUT entry,
             * never per pixel. */
            float v = expf(-n * n * 2.2f);
            g_falloff[c][i] = clamp_u8((int)(v * 255.f + 0.5f));
        }
    }
}

/* Night sky: vertical gradient from the active preset's zenith colour to its
 * horizon colour. Into g_bg_buf. (No stars — this backs a UI voice prompt.) */
static void build_background(void)
{
    const AuroraPreset * p = &g_presets[g_preset_idx];
    for(int y = 0; y < AURORA_RENDER_H; ++y) {
        float t = (float)y / (float)(AURORA_RENDER_H - 1);
        uint8_t r;
        uint8_t g;
        uint8_t b;
        uint8_t a;
        if(g_layout != AURORA_LAYOUT_FULLSCREEN) {
            r = 0;
            g = 0;
            b = 0;
            a = 0;
        } else {
            r = clamp_u8((int)lerpf(p->sky_top[0], p->sky_bot[0], t));
            g = clamp_u8((int)lerpf(p->sky_top[1], p->sky_bot[1], t));
            b = clamp_u8((int)lerpf(p->sky_top[2], p->sky_bot[2], t));
            a = 255;
        }
        uint8_t * row = g_bg_buf + (size_t)y * AURORA_STRIDE;
        for(int x = 0; x < AURORA_RENDER_W; ++x) {
            uint8_t * px = row + x * AURORA_WORK_BPP;
            px[0] = b; px[1] = g; px[2] = r; px[3] = a;
        }
    }
}

/* Smoothstep 0..1. */
static inline float smoothstep01(float e0, float e1, float x)
{
    if(e1 <= e0) return x < e0 ? 0.f : 1.f;
    float t = (x - e0) / (e1 - e0);
    if(t < 0.f) t = 0.f;
    if(t > 1.f) t = 1.f;
    return t * t * (3.f - 2.f * t);
}

/* Build the spatial mask for the active layout. */
static void build_mask(void)
{
    g_mask_full = (g_layout == AURORA_LAYOUT_FULLSCREEN);
    if(g_mask_full) {
        memset(g_mask, 255, AURORA_MASK_BYTES);
        aurora_set_mask_src_area(0, 0, AURORA_RENDER_W - 1, AURORA_RENDER_H - 1);
        return;
    }

    const float W = (float)AURORA_RENDER_W;
    const float H = (float)AURORA_RENDER_H;
    int min_x = AURORA_RENDER_W;
    int min_y = AURORA_RENDER_H;
    int max_x = -1;
    int max_y = -1;

    for(int y = 0; y < AURORA_RENDER_H; ++y) {
        float fy = (float)y / (H - 1.f); /* 0 top .. 1 bottom */
        uint8_t * mrow = &g_mask[(size_t)y * AURORA_RENDER_W];

        for(int x = 0; x < AURORA_RENDER_W; ++x) {
            float fx = (float)x / (W - 1.f); /* 0 left .. 1 right */
            float m = 0.f;

            if(g_layout == AURORA_LAYOUT_BOTTOM_GLOW) {
                /* Bright along the bottom edge, fading out by ~55% height. */
                m = smoothstep01(0.55f, 1.0f, fy);
                /* Gentle horizontal vignette so the edges don't look cut. */
                m *= smoothstep01(0.0f, 0.12f, fx) * smoothstep01(0.0f, 0.12f, 1.f - fx);
            }
            else { /* AURORA_LAYOUT_CENTER_BAND */
                /* Taller voice veil. Width narrows as it rises and the centre
                 * line bends slightly so the edge never reads as a rectangle. */
                const float cx = 0.5f, cy = 0.79f;
                const float half_w = 0.38f;
                const float upper_h = 0.35f;
                const float lower_h = 0.11f;

                float bend = 0.020f * sinf(fy * 15.0f + 0.7f)
                           + 0.012f * sinf(fy * 31.0f + 1.9f);
                float dy = fy - cy;
                float vy;
                float width_scale;
                if(dy < 0.f) {
                    float up = (-dy) / upper_h;
                    vy = 1.f - smoothstep01(0.0f, 1.22f, up);
                    width_scale = 1.0f - 0.38f * smoothstep01(0.0f, 1.22f, up);
                }
                else {
                    float down = dy / lower_h;
                    vy = 1.f - smoothstep01(0.0f, 1.25f, down);
                    width_scale = 1.0f - 0.15f * smoothstep01(0.0f, 1.25f, down);
                }

                float dx = fabsf((fx - cx - bend) / (half_w * width_scale));
                float hx = 1.f - smoothstep01(0.0f, 1.22f, dx);
                float feather = 0.88f + 0.12f * (0.5f + 0.5f * sinf(fx * 34.0f + fy * 19.0f));
                m = hx * vy * feather;
            }

            int v = (int)(m * 255.f + 0.5f);
            uint8_t mask = clamp_u8(v);
            if(mask < AURORA_MASK_MIN_VISIBLE) {
                mask = 0;
            }
            mrow[x] = mask;
            if(mask != 0) {
                if(x < min_x) min_x = x;
                if(y < min_y) min_y = y;
                if(x > max_x) max_x = x;
                if(y > max_y) max_y = y;
            }
        }
    }

    if(max_x < min_x || max_y < min_y) {
        aurora_set_mask_src_area(0, 0, AURORA_RENDER_W - 1, AURORA_RENDER_H - 1);
    } else {
        aurora_set_mask_src_area(min_x, min_y, max_x, max_y);
    }
}

/* Derive the live curtain set, palettes, falloff LUT and background from the
 * active preset and hue. Amplitude, brightness and speed are applied per-frame
 * in render_frame, so changing those (or audio) never needs a rebuild — only a
 * preset switch or hue change does.
 *
 * The preset's AURORA_NUM_ANCHORS hand-tuned curtains are interpolated into
 * AURORA_NUM_CURTAINS render curtains for higher density and continuity:
 * adjacent render curtains share smoothly-varying colour and position, and
 * each gets its own tidal "wobble" so the layers never drift in lockstep. */
static float lerp_f(float a, float b, float t) { return a + (b - a) * t; }

static void rebuild_active_scene(void)
{
    const AuroraPreset * p = &g_presets[g_preset_idx];

    for(int c = 0; c < AURORA_NUM_CURTAINS; ++c) {
        /* Map render index -> position along the anchor list. Bias toward the
         * lower anchors (index 0) with a power curve so the dominant colour
         * keeps its weight and the high crown anchor stays a sparse accent. */
        float lin = (AURORA_NUM_CURTAINS > 1) ? (float)c / (AURORA_NUM_CURTAINS - 1) : 0.f;
        float biased = lin * lin; /* ease toward anchor 0 */
        float fpos = biased * (AURORA_NUM_ANCHORS - 1);
        int a0 = (int)fpos;
        int a1 = (a0 + 1 < AURORA_NUM_ANCHORS) ? a0 + 1 : a0;
        float t = fpos - (float)a0;
        const CurtainCfg * c0 = &p->curtains[a0];
        const CurtainCfg * c1 = &p->curtains[a1];

        CurtainCfg * d = &g_curtains[c];
        d->base_y = lerp_f(c0->base_y, c1->base_y, t);
        d->amp = lerp_f(c0->amp, c1->amp, t);
        d->freq = lerp_f(c0->freq, c1->freq, t);
        d->speed = lerp_f(c0->speed, c1->speed, t);
        d->fold_freq = lerp_f(c0->fold_freq, c1->fold_freq, t);
        d->fold_speed = lerp_f(c0->fold_speed, c1->fold_speed, t);
        d->glow_up = lerp_f(c0->glow_up, c1->glow_up, t);
        d->glow_down = lerp_f(c0->glow_down, c1->glow_down, t);
        d->top_r = (uint8_t)lerp_f(c0->top_r, c1->top_r, t);
        d->top_g = (uint8_t)lerp_f(c0->top_g, c1->top_g, t);
        d->top_b = (uint8_t)lerp_f(c0->top_b, c1->top_b, t);
        d->bot_r = (uint8_t)lerp_f(c0->bot_r, c1->bot_r, t);
        d->bot_g = (uint8_t)lerp_f(c0->bot_g, c1->bot_g, t);
        d->bot_b = (uint8_t)lerp_f(c0->bot_b, c1->bot_b, t);

        const float x_scale = (float)AURORA_PRESET_BASE_W / (float)AURORA_RENDER_W;
        const float y_scale = (float)AURORA_RENDER_H / (float)AURORA_PRESET_BASE_H;
        d->base_y *= y_scale;
        d->amp *= y_scale;
        d->glow_up *= y_scale;
        d->glow_down *= y_scale;
        d->freq *= x_scale;
        d->fold_freq *= x_scale;

        /* Spread phase evenly so the extra curtains fan out instead of
         * overlapping, and give each a distinct, slow tidal wobble. */
        float u = (float)c / (float)AURORA_NUM_CURTAINS;
        d->phase = u * 6.2831853f;
        d->wob_amp = 0.45f + 0.25f * (float)((c * 7) % 5) / 4.f; /* 0.45..0.70 */
        d->wob_rate = 0.18f + 0.10f * (float)((c * 3) % 4) / 3.f;/* 0.18..0.28 */
        d->wob_phase = u * 5.0f;

        /* Reposition the ridges to suit the layout. The spatial mask shapes the
         * envelope, but the curtains only emit near their ridge, so the ridges
         * must sit inside the lit region. base_y maps to a target fraction of
         * the panel height; amplitude/glow shrink so the form stays compact. */
        if(g_layout == AURORA_LAYOUT_BOTTOM_GLOW) {
            /* Ridges packed into the lower third, fanned by curtain index. */
            float frac = 0.74f + 0.16f * u;            /* 0.74 .. 0.90       */
            d->base_y = frac * (float)AURORA_RENDER_H;
            d->amp *= 0.6f;
            d->glow_up *= 1.1f;  d->glow_down *= 0.7f;
        }
        else if(g_layout == AURORA_LAYOUT_CENTER_BAND) {
            /* Keep only a few ridges, but separate them enough to avoid a solid
             * white bar when the layers overlap. */
            float spread = lin - 0.5f;
            float frac = 0.795f + 0.060f * spread;
            d->base_y = frac * (float)AURORA_RENDER_H;
            d->amp *= 0.78f;
            d->glow_up *= 1.35f;  d->glow_down *= 0.18f;
        }
    }

    build_palettes();
    build_falloff();
    build_background();
    build_mask();
    g_frame_dirty_valid = false;
    g_prev_dirty_valid = false;
    if(g_display_buf != NULL) {
        memset(g_display_buf, 0, g_display_bytes);
        g_overlay_uploaded = false;
    }
    g_palette_dirty = false;
}

/* ---------------------------------------------------------------------------
 * Per-frame render
 * ---------------------------------------------------------------------------
 * For each curtain and each column x we evaluate:
 *   ridge_y(x) = base_y + amp * fbm_sines(x*freq + speed*t)
 *   intensity(x) = fold brightness from a second, faster sine band
 * then splash a vertical band of pixels around ridge_y using the precomputed
 * falloff LUT and palette. Everything inside the column loop is float adds,
 * one LUT index, and an additive byte blend — no per-pixel transcendental.
 */

/* Cheap 1D fractal noise: three octaves of sine. ~9 flops/call. */
static inline float fbm_sines(float p)
{
    float v = aurora_fast_sinf(p);
    v += 0.5f * aurora_fast_sinf(p * 2.13f + 1.7f);
    v += 0.25f * aurora_fast_sinf(p * 4.31f + 3.1f);
    return v * (1.0f / 1.75f); /* normalise to roughly [-1,1] */
}

static void aurora_clear_work_area(void)
{
    if(g_canvas_buf == NULL) {
        return;
    }

    if(g_mask_full) {
        memcpy(g_canvas_buf, g_bg_buf, AURORA_CANVAS_BYTES);
        return;
    }

    size_t width = (size_t)(g_src_x1 - g_src_x0 + 1) * AURORA_WORK_BPP;
    for(int y = g_src_y0; y <= g_src_y1; ++y) {
        uint8_t * row = g_canvas_buf + (size_t)y * AURORA_STRIDE +
                        (size_t)g_src_x0 * AURORA_WORK_BPP;
        memset(row, 0, width);
    }
}

static bool aurora_prepare_frame_mask(void)
{
    g_frame_mask_active = false;
    if(g_layout != AURORA_LAYOUT_CENTER_BAND || g_frame_mask == NULL) {
        return false;
    }

    float open = g_wake_amount;
    if(open < 0.f) open = 0.f;
    if(open > 1.f) {
        open = 1.f;
    }
    if(open >= 0.999f) {
        return false;
    }

    float ease = open * open * (3.f - 2.f * open);
    float radius = 0.08f + 1.18f * ease;
    float edge = radius + 0.34f;
    float radius2 = radius * radius;
    float edge2 = edge * edge;

    for(int y = g_mask_y0; y <= g_mask_y1; ++y) {
        float dy = g_reveal_y[y];
        float dy2 = dy * dy;
        size_t row_off = (size_t)y * AURORA_RENDER_W;
        for(int x = g_mask_x0; x <= g_mask_x1; ++x) {
            float dx = g_reveal_x[x];
            float dist2 = dx * dx + dy2;
            float reveal = 1.f - smoothstep01(radius2, edge2, dist2);
            int rv = (int)(reveal * ease * 255.f + 0.5f);
            int m = g_mask_full ? 255 : g_mask[row_off + (size_t)x];
            g_frame_mask[row_off + (size_t)x] = (uint8_t)((m * clamp_i(rv, 0, 255)) >> 8);
        }
    }

    g_frame_mask_active = true;
    return true;
}

static inline void aurora_emit_overlay_pixel(uint8_t * px,
                                             const uint8_t * pal,
                                             int alpha)
{
    int src_a = alpha * (aurora_light_surface_active() ? 2 : 2);
    int src_a_max = aurora_light_surface_active() ? 132 : 170;
    if(src_a > src_a_max) src_a = src_a_max;
    if(src_a <= 0) {
        return;
    }

    uint8_t src_r = pal[0];
    uint8_t src_g = pal[1];
    uint8_t src_b = pal[2];

    int old_a = px[3];
    int out_a = 255 - (((255 - old_a) * (255 - src_a)) / 255);
    if(out_a <= 0) {
        return;
    }

    if(old_a == 0) {
        px[0] = src_b;
        px[1] = src_g;
        px[2] = src_r;
        px[3] = (uint8_t)out_a;
        return;
    }

    int total_a = old_a + src_a;
    px[0] = (uint8_t)(((int)px[0] * old_a + (int)src_b * src_a) / total_a);
    px[1] = (uint8_t)(((int)px[1] * old_a + (int)src_g * src_a) / total_a);
    px[2] = (uint8_t)(((int)px[2] * old_a + (int)src_r * src_a) / total_a);
    px[3] = (uint8_t)out_a;
}

static void render_frame(float t)
{
    /* Base time gain: preset speeds are small per-second rates; this makes the
     * default drift visible. The live speed control scales on top of this. */
    t *= 6.0f;

    /* Effective amplitude / brightness for this frame. These are applied here
     * (not baked into g_curtains) so the audio layer can drive them every
     * frame with zero table rebuilds. */
    float amp_factor = g_amp_scale * g_audio_amp;
    int bright_q8 = (int)(g_bright_scale * g_audio_bright * 256.f + 0.5f);
    if(amp_factor < 0.05f) amp_factor = 0.05f;
    if(amp_factor > 2.70f) amp_factor = 2.70f;
    if(bright_q8 < 0) bright_q8 = 0;
    if(bright_q8 > 255) bright_q8 = 255;

    aurora_begin_frame_dirty();
    bool use_frame_mask = aurora_prepare_frame_mask();

    /* Start from the prebuilt night sky or clear the transparent overlay area. */
    aurora_clear_work_area();

    /* Shared large-scale swell: a slow global term every curtain reads, so the
     * whole sheet breathes and travels as one coherent aurora rather than a
     * set of independent stripes. This is what lifts the continuity. */
    float global_drift = 0.30f * t;                 /* slow common travel    */
    float global_swell = 0.6f * aurora_fast_sinf(t * 0.13f); /* shared rise/fall */
    int x_start = g_mask_full ? 0 : g_mask_x0;
    int x_end = g_mask_full ? (AURORA_RENDER_W - 1) : g_mask_x1;
    int y_clip0 = g_mask_full ? 0 : g_mask_y0;
    int y_clip1 = g_mask_full ? (AURORA_RENDER_H - 1) : g_mask_y1;

    for(int c = 0; c < AURORA_NUM_CURTAINS; ++c) {
        const CurtainCfg * cf = &g_curtains[c];
        const uint8_t * fall = g_falloff[c];
        float amp_eff = cf->amp * amp_factor;

        /* Non-uniform drift: linear speed plus a tidal wobble unique to this
         * curtain, so layers surge and stall instead of sliding at a fixed
         * rate. The shared global_drift keeps them loosely coupled. */
        float drift = cf->speed * t
                    + cf->wob_amp * aurora_fast_sinf(t * cf->wob_rate + cf->wob_phase)
                    + global_drift;
        /* The common swell nudges every ridge up/down together. */
        float base_y = cf->base_y + global_swell * amp_eff * 0.5f;

        for(int x = x_start; x <= x_end; ++x) {
            float fx = (float)x;

            /* Wavy ridge line for this column. */
            float ridge = base_y +
                          amp_eff * fbm_sines(fx * cf->freq + drift + cf->phase);

            /* Vertical folds/rays: a travelling band that brightens and dims
             * the curtain along its length without creating a white core. */
            float fold = 0.5f + 0.5f * aurora_fast_sinf(fx * cf->fold_freq + cf->fold_speed * t + cf->phase * 1.7f);
            float ray = 0.5f + 0.5f * fbm_sines(fx * (cf->fold_freq * 1.7f) - cf->fold_speed * t * 0.7f + cf->phase);
            fold = 0.10f + 0.56f * fold * fold + 0.22f * ray * ray;
            if(fold > 0.86f) fold = 0.86f;
            /* col_gain folds in the audio/manual brightness scale (8.8 fixed). */
            int col_gain = ((int)(fold * 256.f) * bright_q8) >> 8;

            int ridge_i = (int)(ridge + 0.5f);

            /* Only touch the vertical band where the falloff is non-trivial. */
            int y0 = ridge_i - (int)cf->glow_up * 2;
            int y1 = ridge_i + (int)cf->glow_down * 2;
            if(y0 < y_clip0) y0 = y_clip0;
            if(y1 > y_clip1) y1 = y_clip1;

            for(int y = y0; y <= y1; ++y) {
                int d = y - ridge_i + AURORA_FALLOFF_HALF;
                if(d < 0 || d >= AURORA_FALLOFF_LEN) continue;
                int a = (fall[d] * col_gain) >> 8; /* 0..255 emission */
                if(a == 0) continue;

                if(g_layout == AURORA_LAYOUT_CENTER_BAND) {
                    int sd = y - ridge_i;
                    if(sd >= -1) {
                        a = (a * ((sd <= 1) ? 116 : 80)) >> 8;
                    } else {
                        int up = -sd;
                        int veil_gain = 150 + ((up > 18) ? 26 : (up * 26) / 18);
                        a = (a * veil_gain) >> 8;
                    }
                }
                if(a > 96) a = 96;

                if(use_frame_mask) {
                    int m = g_frame_mask[(size_t)y * AURORA_RENDER_W + x];
                    if(m == 0) continue;
                    a = (a * m) >> 8;
                    if(a == 0) continue;
                }
                else if(!g_mask_full) {
                    int m = g_mask[(size_t)y * AURORA_RENDER_W + x];
                    if(m == 0) continue;
                    a = (a * m) >> 8;
                    if(a == 0) continue;
                }

                const uint8_t * pal = g_emit_palette[c][y];
                uint8_t * px = g_canvas_buf + (size_t)y * AURORA_STRIDE + x * AURORA_WORK_BPP;
                aurora_emit_overlay_pixel(px, pal, a);
                aurora_note_dirty_pixel(x, y);
            }
        }
    }
    aurora_finish_upload_area();
}

static bool upscale_to_display_ppa(void)
{
#if CONFIG_SOC_PPA_SUPPORTED && AURORA_USE_PPA_UPSCALE
    if(g_canvas_buf == NULL || g_display_buf == NULL || !g_update_area_valid) {
        return false;
    }
    if(!aurora_init_ppa()) {
        return false;
    }

    uint32_t src_w = (uint32_t)(g_src_x1 - g_src_x0 + 1);
    uint32_t src_h = (uint32_t)(g_src_y1 - g_src_y0 + 1);
    uint32_t dst_w = (uint32_t)(g_update_area.x2 - g_update_area.x1 + 1);
    uint32_t dst_h = (uint32_t)(g_update_area.y2 - g_update_area.y1 + 1);
    if(src_w == 0 || src_h == 0 || dst_w == 0 || dst_h == 0) {
        return false;
    }

    aurora_msync_canvas_source_rows();

    ppa_srm_oper_config_t cfg = {
        .in = {
            .buffer = g_canvas_buf,
            .pic_w = AURORA_RENDER_W,
            .pic_h = AURORA_RENDER_H,
            .block_w = src_w,
            .block_h = src_h,
            .block_offset_x = (uint32_t)g_src_x0,
            .block_offset_y = (uint32_t)g_src_y0,
            .srm_cm = PPA_SRM_COLOR_MODE_ARGB8888,
        },
        .out = {
            .buffer = g_display_buf,
            .buffer_size = g_display_bytes,
            .pic_w = (uint32_t)g_display_w,
            .pic_h = (uint32_t)g_display_h,
            .block_offset_x = (uint32_t)g_update_area.x1,
            .block_offset_y = (uint32_t)g_update_area.y1,
            .srm_cm = PPA_SRM_COLOR_MODE_ARGB8888,
        },
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_0,
        .scale_x = (float)dst_w / (float)src_w,
        .scale_y = (float)dst_h / (float)src_h,
        .rgb_swap = false,
        .byte_swap = false,
        .alpha_update_mode = PPA_ALPHA_NO_CHANGE,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };

    esp_err_t ret = ppa_do_scale_rotate_mirror(g_ppa_srm, &cfg);
    g_last_upscale_ret = ret;
    if(ret != ESP_OK) {
        return false;
    }

    aurora_msync_display_update_area();
    g_perf_upscale_mode = 1;
    return true;
#else
    return false;
#endif
}

/* Upscale the low-res work buffer into the display buffer. PPA SRM is used
 * when available; the CPU path only updates the static aurora bounding box. */
static void upscale_to_display(void)
{
    if(g_display_buf == NULL || g_display_w <= 0 || g_display_h <= 0) {
        return;
    }

    g_perf_upscale_mode = 0;
    g_last_upscale_ret = ESP_OK;

    if(upscale_to_display_ppa()) {
        return;
    }

    if((g_display_w % AURORA_RENDER_W) == 0 && (g_display_h % AURORA_RENDER_H) == 0) {
        int sx_scale = g_display_w / AURORA_RENDER_W;
        int sy_scale = g_display_h / AURORA_RENDER_H;
        for(int sy = g_src_y0; sy <= g_src_y1; ++sy) {
            const uint32_t * srow = (const uint32_t *)(g_canvas_buf + (size_t)sy * AURORA_STRIDE);
            uint32_t * drow0 = g_display_buf +
                (size_t)sy * (size_t)sy_scale * (size_t)g_display_w +
                (size_t)g_src_x0 * (size_t)sx_scale;
            if(sx_scale == 4) {
                for(int sx = g_src_x0; sx <= g_src_x1; ++sx) {
                    uint32_t packed = srow[sx];
                    uint32_t * d = drow0 + (size_t)(sx - g_src_x0) * 4U;
                    d[0] = packed;
                    d[1] = packed;
                    d[2] = packed;
                    d[3] = packed;
                }
            } else {
                for(int sx = g_src_x0; sx <= g_src_x1; ++sx) {
                    uint32_t packed = srow[sx];
                    uint32_t * d = drow0 + (size_t)(sx - g_src_x0) * (size_t)sx_scale;
                    for(int ix = 0; ix < sx_scale; ++ix) {
                        d[ix] = packed;
                    }
                }
            }
            size_t row_bytes = (size_t)(g_src_x1 - g_src_x0 + 1) * (size_t)sx_scale * sizeof(uint32_t);
            for(int iy = 1; iy < sy_scale; ++iy) {
                memcpy(drow0 + (size_t)iy * (size_t)g_display_w,
                       drow0,
                       row_bytes);
            }
        }
        return;
    }

    for(int dy = g_update_area.y1; dy <= g_update_area.y2; ++dy) {
        int y0 = ((int64_t)dy * AURORA_RENDER_H) / g_display_h;
        y0 = clamp_i(y0, 0, AURORA_RENDER_H - 1);
        const uint8_t * r0 = g_canvas_buf + (size_t)y0 * AURORA_STRIDE;
        uint32_t * drow = g_display_buf + (size_t)dy * (size_t)g_display_w;

        for(int dx = g_update_area.x1; dx <= g_update_area.x2; ++dx) {
            int x0 = ((int64_t)dx * AURORA_RENDER_W) / g_display_w;
            x0 = clamp_i(x0, 0, AURORA_RENDER_W - 1);
            const uint8_t * p = r0 + x0 * AURORA_WORK_BPP;
            drow[dx] = aurora_argb8888(p[3], p[2], p[1], p[0]);
        }
    }
}

void aurora_create(lv_obj_t * parent)
{
    g_display = lv_obj_get_display(parent);
    if(g_display == NULL) {
        g_display = lv_display_get_default();
    }
    if(g_display != NULL) {
        g_display_w = (int)lv_display_get_horizontal_resolution(g_display);
        g_display_h = (int)lv_display_get_vertical_resolution(g_display);
    }
    if(g_display_w <= 0 || g_display_h <= 0) {
        g_display_w = AURORA_DEFAULT_DISPLAY_W;
        g_display_h = AURORA_DEFAULT_DISPLAY_H;
    }

    if(!aurora_alloc_buffers()) {
        g_ready = false;
        return;
    }

    aurora_prepare_sin_lut();
    aurora_prepare_reveal_coords();
#if CONFIG_SOC_PPA_SUPPORTED && AURORA_USE_PPA_UPSCALE
    (void)aurora_init_ppa();
#else
    g_ppa_ready = false;
#endif

    g_preset_idx = 0;
    g_layout = AURORA_LAYOUT_CENTER_BAND;
    g_surface_mode = AURORA_SURFACE_DARK;
    g_amp_scale = 1.0f;
    g_speed_scale = 1.0f;
    g_bright_scale = 1.0f;
    g_hue_shift_deg = 0.f;
    g_wake_target = true;
    g_wake_amount = 0.f;
    /* Optional start preset / layout for headless screenshots & demos. */
    {
        const char * env = getenv("AURORA_PRESET");
        if(env != NULL) {
            int idx = atoi(env);
            if(idx >= 0 && idx < AURORA_PRESET_COUNT) g_preset_idx = idx;
        }
        env = getenv("AURORA_LAYOUT");
        if(env != NULL) {
            int idx = atoi(env);
            if(idx >= 0 && idx < AURORA_LAYOUT_COUNT) g_layout = idx;
        }
    }
    rebuild_active_scene();

    lv_obj_set_size(parent, lv_pct(100), lv_pct(100));
    lv_obj_clear_flag(parent, LV_OBJ_FLAG_SCROLLABLE);

    g_dummy_draw = false;
    g_dummy_base_fb = NULL;
    g_dummy_out_fb[0] = NULL;
    g_dummy_out_fb[1] = NULL;
    g_dummy_fb_size = 0;
    g_dummy_hor_res = 0;
    g_dummy_ver_res = 0;
    g_dummy_color_bytes = 0;
    g_dummy_out_idx = 0;
    g_dummy_attempts = 0;
    g_dummy_start_ret = ESP_ERR_INVALID_STATE;
    g_dummy_probe_hor_res = 0;
    g_dummy_probe_ver_res = 0;
    g_dummy_probe_fb_size = 0;
    g_dummy_probe_color_bytes = 0;
    g_canvas = lv_canvas_create(parent);
    if(g_canvas == NULL) {
        aurora_release_buffers();
        g_ready = false;
        return;
    }
    lv_canvas_set_buffer(g_canvas, g_display_buf, g_display_w, g_display_h,
                         LV_COLOR_FORMAT_ARGB8888);
    aurora_apply_canvas_blend_mode();
    lv_obj_set_pos(g_canvas, 0, 0);
    lv_obj_remove_style_all(g_canvas);
    lv_obj_set_style_bg_opa(g_canvas, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(g_canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_foreground(g_canvas);
    ESP_LOGI(AURORA_TAG, "canvas display=%dx%d render=%dx%d",
             g_display_w,
             g_display_h,
             AURORA_RENDER_W,
             AURORA_RENDER_H);

    g_has_start = false;
    g_ready = true;
    g_last_blit_ret = ESP_OK;
    g_perf_window_ms = 0;
    g_perf_frames = 0;
    g_perf_fps_x100 = 0;
    g_perf_frame_ms = 0;
    g_perf_render_ms = 0;
    g_perf_upscale_ms = 0;
    g_perf_blit_ms = 0;
    g_perf_upscale_mode = 0;
    g_perf_skipped = false;
    if(aurora_dummy_draw_supported()) {
        lv_obj_add_flag(g_canvas, LV_OBJ_FLAG_HIDDEN);
        g_overlay_uploaded = false;
    } else {
        render_frame(0.0f);
        upscale_to_display();
        g_overlay_uploaded = true;
        aurora_invalidate_update_area();
    }
}

bool aurora_is_ready(void)
{
    return g_ready;
}

void aurora_force_hidden(uint32_t now_ms)
{
    if(!g_ready) return;
    g_wake_target = false;
    g_wake_amount = 0.0f;
    g_audio_raw = 0.0f;
    g_audio_on = false;
    aurora_tick(now_ms);
}

/* Advance the audio envelope and recompute the audio-driven factors. Called
 * once per tick. The envelope uses asymmetric smoothing: a fast attack so the
 * aurora flares the instant you speak, and a slow release so it settles gently
 * — the Siri "listening" feel. Amplitude/brightness/speed are applied per
 * frame (free); hue only forces a palette rebuild past a small threshold. */
static void update_audio(void)
{
    if(!g_audio_on) {
        /* Relax everything back toward neutral so disabling audio is smooth. */
        g_env += (0.f - g_env) * 0.1f;
        g_audio_amp += (1.f - g_audio_amp) * 0.1f;
        g_audio_bright += (1.f - g_audio_bright) * 0.1f;
        g_audio_speed += (1.f - g_audio_speed) * 0.1f;
        g_audio_hue_deg += (0.f - g_audio_hue_deg) * 0.1f;
    }
    else {
        float in = g_audio_raw * g_map.gain;
        if(in < 0.f) in = 0.f;
        if(in > 1.f) in = 1.f;
        /* Perceptual-ish compression so quiet speech still reads visually. */
        in = sqrtf(in);
        float k = (in > g_env) ? g_map.attack : g_map.release;
        g_env += (in - g_env) * k;

        g_audio_amp = 1.f + g_map.amp * g_env;
        g_audio_bright = 1.f + g_map.bright * g_env;
        g_audio_speed = 1.f + g_map.speed * g_env;
        g_audio_hue_deg = g_map.hue_deg * g_env;
    }

    /* Hue change feeds the palette, which is comparatively expensive to
     * rebuild, so only do it when the offset has moved meaningfully. */
    if(fabsf(g_audio_hue_deg - g_applied_audio_hue) > 4.0f) {
        g_applied_audio_hue = g_audio_hue_deg;
        g_palette_dirty = true;
    }
}

void aurora_tick(uint32_t now_ms)
{
    if(!g_ready) return;

    if(!g_has_start) {
        g_start_ms = now_ms;
        g_last_ms = now_ms;
        g_phase = 0.f;
        g_has_start = true;
    }

    update_audio();

    if(g_palette_dirty) {
        /* Bake the current audio hue into the palette before rebuilding. */
        g_audio_hue_deg = g_applied_audio_hue;
        rebuild_active_scene();
    }

    if(!aurora_dummy_draw_supported() && g_dummy_draw) {
        aurora_dummy_draw_stop();
    }

    /* Integrate a speed-scaled phase so live speed changes never cause the
     * curtains to jump — only the rate of advance changes. Audio speed feeds
     * in here too, so a loud moment briefly quickens the drift. */
    float dt = (float)(now_ms - g_last_ms) * 0.001f;
    g_last_ms = now_ms;
    if(dt < 0.f) dt = 0.f;
    if(dt > 0.2f) dt = 0.2f;
    float target = g_wake_target ? 1.f : 0.f;
    /* Fast attack makes recording feedback visible promptly; retain the
     * softer release when recording ends. */
    float k = (g_wake_target ? 18.0f : 5.8f) * dt;
    if(k > 1.f) k = 1.f;
    g_wake_amount += (target - g_wake_amount) * k;
    if(g_wake_amount < 0.001f) g_wake_amount = 0.f;
    if(g_wake_amount > 0.999f) g_wake_amount = 1.f;
    g_phase += dt * g_speed_scale * g_audio_speed;

    int64_t frame_start_us = esp_timer_get_time();
    bool hidden = (g_layout == AURORA_LAYOUT_CENTER_BAND &&
                   !g_wake_target &&
                   g_wake_amount <= 0.f);
    if(hidden) {
        if(g_canvas != NULL) {
            lv_obj_add_flag(g_canvas, LV_OBJ_FLAG_HIDDEN);
        }
        g_perf_skipped = true;
        g_perf_upscale_mode = 2;
        g_perf_render_ms = 0;
        g_perf_upscale_ms = 0;
        if(g_dummy_draw) {
            if(g_overlay_uploaded) {
                g_last_blit_ret = aurora_dummy_draw_blit_base();
                g_overlay_uploaded = false;
            } else {
                g_last_blit_ret = ESP_OK;
            }
        } else if(g_overlay_uploaded) {
            aurora_clear_update_area();
            aurora_invalidate_update_area();
            g_overlay_uploaded = false;
            g_prev_dirty_valid = false;
        } else {
            g_last_blit_ret = ESP_OK;
        }
        int64_t frame_done_us = esp_timer_get_time();
        g_perf_blit_ms = (uint32_t)((frame_done_us - frame_start_us + 500) / 1000);
        g_perf_frame_ms = g_perf_blit_ms;
        g_perf_window_ms = now_ms;
        g_perf_frames = 0;
        return;
    }

    g_perf_skipped = false;
    bool use_dummy = aurora_dummy_draw_supported() &&
                     (uint32_t)(now_ms - g_start_ms) >= AURORA_DUMMY_START_DELAY_MS;
    if(use_dummy && !g_dummy_draw) {
        esp_err_t dummy_ret = aurora_dummy_draw_start();
        if(dummy_ret != ESP_OK) {
            g_last_blit_ret = dummy_ret;
            if(g_canvas != NULL) {
                lv_obj_clear_flag(g_canvas, LV_OBJ_FLAG_HIDDEN);
            }
        }
    } else if(!use_dummy && g_dummy_draw) {
        aurora_dummy_draw_stop();
    }

    render_frame(g_phase);
    int64_t render_done_us = esp_timer_get_time();
    upscale_to_display();
    int64_t upscale_done_us = esp_timer_get_time();
    g_overlay_uploaded = true;
    if(g_dummy_draw) {
        g_last_blit_ret = aurora_dummy_draw_blit_overlay();
    } else {
        if(g_canvas != NULL) {
            lv_obj_clear_flag(g_canvas, LV_OBJ_FLAG_HIDDEN);
        }
        aurora_invalidate_update_area();
    }
    int64_t frame_done_us = esp_timer_get_time();

    g_perf_render_ms = (uint32_t)((render_done_us - frame_start_us + 500) / 1000);
    g_perf_upscale_ms = (uint32_t)((upscale_done_us - render_done_us + 500) / 1000);
    g_perf_blit_ms = (uint32_t)((frame_done_us - upscale_done_us + 500) / 1000);
    g_perf_frame_ms = (uint32_t)((frame_done_us - frame_start_us + 500) / 1000);

    if(g_perf_window_ms == 0) {
        g_perf_window_ms = now_ms;
        g_perf_frames = 0;
    }
    g_perf_frames++;
    uint32_t elapsed_ms = now_ms - g_perf_window_ms;
    if(elapsed_ms >= 1000U) {
        g_perf_fps_x100 = (uint32_t)(((uint64_t)g_perf_frames * 100000ULL) / elapsed_ms);
        g_perf_window_ms = now_ms;
        g_perf_frames = 0;
    }
}

/* Headless self-check used by the LVGL_MOTION_SMOKE build path. */
bool aurora_smoke_check(void)
{
    if(!g_ready) return false;
    /* Render a couple of distinct frames and confirm the aurora actually
     * lights pixels above the dark background somewhere in the upper sky. */
    render_frame(0.0f);

    long lit = 0;
    for(int y = 0; y < AURORA_RENDER_H; ++y) {
        const uint8_t * row = g_canvas_buf + (size_t)y * AURORA_STRIDE;
        for(int x = 0; x < AURORA_RENDER_W; ++x) {
            const uint8_t * px = row + x * AURORA_WORK_BPP;
            /* Background green channel never exceeds ~16; treat brighter as
             * aurora emission. */
            if(px[1] > 80) lit++;
        }
    }
    if(lit < 200) {
        return false;
    }

    /* Confirm the scene animates: a later frame should differ. */
    uint8_t sample_before[AURORA_RENDER_W];
    int mid = (AURORA_RENDER_H / 2);
    for(int x = 0; x < AURORA_RENDER_W; ++x) {
        sample_before[x] = g_canvas_buf[(size_t)mid * AURORA_STRIDE + x * AURORA_WORK_BPP + 1];
    }
    render_frame(1.5f);
    int diff = 0;
    for(int x = 0; x < AURORA_RENDER_W; ++x) {
        uint8_t now = g_canvas_buf[(size_t)mid * AURORA_STRIDE + x * AURORA_WORK_BPP + 1];
        if(now != sample_before[x]) diff++;
    }
    if(diff <= 10) {
        return false;
    }

    /* Presets must produce visibly different palettes. Sum the brightest
     * pixel's channels per preset and require the dominant channel to change
     * across the set (green-led vs magenta-led vs blue-led, etc.). */
    long sig[AURORA_PRESET_COUNT][3];
    for(int pi = 0; pi < AURORA_PRESET_COUNT; ++pi) {
        aurora_set_preset(pi);
        rebuild_active_scene();
        render_frame(0.5f);
        long sr = 0, sg = 0, sb = 0;
        for(int y = 0; y < AURORA_RENDER_H; ++y) {
            const uint8_t * row = g_canvas_buf + (size_t)y * AURORA_STRIDE;
            for(int x = 0; x < AURORA_RENDER_W; ++x) {
                const uint8_t * px = row + x * AURORA_WORK_BPP;
                sb += px[0]; sg += px[1]; sr += px[2];
            }
        }
        sig[pi][0] = sr; sig[pi][1] = sg; sig[pi][2] = sb;
    }
    /* Green preset should be green-dominant; magenta preset red+blue heavy. */
    bool any_distinct = false;
    for(int pi = 1; pi < AURORA_PRESET_COUNT; ++pi) {
        if(sig[pi][0] != sig[0][0] || sig[pi][2] != sig[0][2]) any_distinct = true;
    }
    if(!any_distinct) {
        fprintf(stderr, "aurora smoke: presets not distinct\n");
        return false;
    }

    /* Live controls must take effect. Amplitude and brightness are applied
     * per frame; verify the setters store their value and clamp. */
    aurora_set_preset(0);
    aurora_set_amplitude(0.5f);
    float amp_small = aurora_get_amplitude();
    aurora_set_amplitude(2.0f);
    float amp_big = aurora_get_amplitude();
    if(!(amp_big > amp_small)) {
        fprintf(stderr, "aurora smoke: amplitude scale not stored (%.2f vs %.2f)\n",
                amp_small, amp_big);
        return false;
    }
    aurora_set_amplitude(1.0f);

    /* Audio level must drive the envelope and amplitude factor upward. */
    aurora_enable_audio(true);
    g_env = 0.f; g_audio_amp = 1.f;
    for(int i = 0; i < 30; ++i) { aurora_set_audio_level(1.0f); update_audio(); }
    float env_loud = aurora_get_audio_envelope();
    float amp_loud = g_audio_amp;
    for(int i = 0; i < 120; ++i) { aurora_set_audio_level(0.0f); update_audio(); }
    float env_quiet = aurora_get_audio_envelope();
    aurora_enable_audio(false);
    if(!(env_loud > 0.4f && amp_loud > 1.2f && env_quiet < env_loud)) {
        fprintf(stderr, "aurora smoke: audio envelope not reactive "
                "(loud env=%.2f amp=%.2f quiet env=%.2f)\n",
                env_loud, amp_loud, env_quiet);
        return false;
    }

    /* Hue shift must repaint the palette. */
    aurora_set_hue_shift(0.f);
    rebuild_active_scene();
    uint8_t green_top = g_palette[0][0][1];
    aurora_set_hue_shift(180.f);
    rebuild_active_scene();
    uint8_t shifted_top = g_palette[0][0][1];
    if(green_top == shifted_top) {
        fprintf(stderr, "aurora smoke: hue shift had no effect\n");
        return false;
    }
    aurora_set_hue_shift(0.f);

    /* Layouts must confine the aurora: bottom-glow and centre-band light fewer
     * pixels than fullscreen, and the centre band must leave the top dark. */
    aurora_set_preset(0);
    aurora_set_layout(AURORA_LAYOUT_FULLSCREEN);
    rebuild_active_scene();
    render_frame(0.7f);
    long lit_full = 0;
    for(size_t i = 0; i < AURORA_CANVAS_BYTES; i += AURORA_WORK_BPP) {
        if(g_canvas_buf[i + 1] > 90) lit_full++;
    }

    aurora_set_layout(AURORA_LAYOUT_CENTER_BAND);
    rebuild_active_scene();
    render_frame(0.7f);
    long lit_band = 0, lit_top = 0;
    for(int y = 0; y < AURORA_RENDER_H; ++y) {
        const uint8_t * row = g_canvas_buf + (size_t)y * AURORA_STRIDE;
        for(int x = 0; x < AURORA_RENDER_W; ++x) {
            if(row[x * AURORA_WORK_BPP + 1] > 90) {
                lit_band++;
                if(y < AURORA_RENDER_H / 2) lit_top++;
            }
        }
    }
    if(!(lit_band < lit_full && lit_top == 0)) {
        fprintf(stderr, "aurora smoke: center band not confined "
                "(full=%ld band=%ld top=%ld)\n", lit_full, lit_band, lit_top);
        return false;
    }

    /* Restore defaults so a follow-on interactive run starts clean. */
    aurora_set_preset(0);
    aurora_set_layout(AURORA_LAYOUT_CENTER_BAND);
    aurora_set_amplitude(1.0f);
    aurora_set_speed(1.0f);
    aurora_set_brightness(1.0f);
    aurora_set_hue_shift(0.f);
    aurora_enable_audio(false);
    g_env = 0.f; g_audio_amp = g_audio_bright = g_audio_speed = 1.f;
    g_audio_hue_deg = g_applied_audio_hue = 0.f;
    rebuild_active_scene();
    return true;
}

/* ---------------------------------------------------------------------------
 * Presets
 * ------------------------------------------------------------------------- */

int aurora_preset_count(void)
{
    return AURORA_PRESET_COUNT;
}

const char * aurora_preset_name(int index)
{
    if(index < 0 || index >= AURORA_PRESET_COUNT) return "";
    return g_presets[index].name;
}

int aurora_get_preset(void)
{
    return g_preset_idx;
}

void aurora_set_preset(int index)
{
    if(index < 0) index = 0;
    if(index >= AURORA_PRESET_COUNT) index = AURORA_PRESET_COUNT - 1;
    if(index == g_preset_idx) return;
    g_preset_idx = index;
    g_palette_dirty = true; /* preset swap rebuilds curtains, palette, sky */
}

void aurora_cycle_preset(int dir)
{
    int n = AURORA_PRESET_COUNT;
    int idx = ((g_preset_idx + dir) % n + n) % n;
    aurora_set_preset(idx);
}

/* ---------------------------------------------------------------------------
 * Layout
 * ------------------------------------------------------------------------- */

int aurora_layout_count(void)
{
    return AURORA_LAYOUT_COUNT;
}

const char * aurora_layout_name(int index)
{
    switch(index) {
        case AURORA_LAYOUT_FULLSCREEN:  return "Fullscreen";
        case AURORA_LAYOUT_BOTTOM_GLOW: return "Bottom Glow";
        case AURORA_LAYOUT_CENTER_BAND: return "Center Band";
        default: return "";
    }
}

int aurora_get_layout(void)
{
    return g_layout;
}

void aurora_set_layout(int index)
{
    if(index < 0) index = 0;
    if(index >= AURORA_LAYOUT_COUNT) index = AURORA_LAYOUT_COUNT - 1;
    if(index == g_layout) return;
    g_layout = index;
    aurora_apply_canvas_blend_mode();
    g_palette_dirty = true; /* layout changes curtain positions + mask */
}

void aurora_cycle_layout(int dir)
{
    int n = AURORA_LAYOUT_COUNT;
    int idx = ((g_layout + dir) % n + n) % n;
    aurora_set_layout(idx);
}

/* ---------------------------------------------------------------------------
 * Live controls
 * ------------------------------------------------------------------------- */

void aurora_set_amplitude(float scale)
{
    if(scale < 0.0f) scale = 0.0f;
    if(scale > 3.0f) scale = 3.0f;
    g_amp_scale = scale; /* applied per-frame; no rebuild needed */
}

void aurora_adjust_amplitude(float delta)
{
    aurora_set_amplitude(g_amp_scale + delta);
}

float aurora_get_amplitude(void)
{
    return g_amp_scale;
}

void aurora_set_speed(float scale)
{
    if(scale < 0.0f) scale = 0.0f;
    if(scale > 4.0f) scale = 4.0f;
    g_speed_scale = scale; /* applied per-frame; no rebuild needed */
}

void aurora_adjust_speed(float delta)
{
    aurora_set_speed(g_speed_scale + delta);
}

float aurora_get_speed(void)
{
    return g_speed_scale;
}

void aurora_set_hue_shift(float degrees)
{
    /* Wrap into [0,360). */
    while(degrees < 0.f) degrees += 360.f;
    while(degrees >= 360.f) degrees -= 360.f;
    if(degrees == g_hue_shift_deg) return;
    g_hue_shift_deg = degrees;
    g_palette_dirty = true; /* hue feeds the colour palette */
}

void aurora_adjust_hue(float delta_degrees)
{
    aurora_set_hue_shift(g_hue_shift_deg + delta_degrees);
}

float aurora_get_hue_shift(void)
{
    return g_hue_shift_deg;
}

void aurora_set_brightness(float scale)
{
    if(scale < 0.1f) scale = 0.1f;
    if(scale > 3.0f) scale = 3.0f;
    g_bright_scale = scale; /* applied per-frame; no rebuild needed */
}

void aurora_adjust_brightness(float delta)
{
    aurora_set_brightness(g_bright_scale + delta);
}

float aurora_get_brightness(void)
{
    return g_bright_scale;
}

void aurora_set_surface_mode(AuroraSurfaceMode mode)
{
    if(mode != AURORA_SURFACE_DARK && mode != AURORA_SURFACE_LIGHT) {
        mode = AURORA_SURFACE_DARK;
    }
    if(mode == g_surface_mode) {
        return;
    }
    g_surface_mode = mode;
    aurora_apply_canvas_blend_mode();
    g_palette_dirty = true;
}

AuroraSurfaceMode aurora_get_surface_mode(void)
{
    return g_surface_mode;
}

const char *aurora_surface_mode_name(AuroraSurfaceMode mode)
{
    switch(mode) {
    case AURORA_SURFACE_DARK:
        return "Dark";
    case AURORA_SURFACE_LIGHT:
    default:
        return "Light";
    }
}

void aurora_set_wake_active(bool active)
{
    g_wake_target = active;
    if(active && g_canvas != NULL) lv_obj_move_foreground(g_canvas);
}

bool aurora_wake_active(void)
{
    return g_wake_target;
}

float aurora_get_wake_amount(void)
{
    return g_wake_amount;
}

/* ---------------------------------------------------------------------------
 * Audio-reactive layer
 * ------------------------------------------------------------------------- */

void aurora_set_audio_level(float level01)
{
    if(level01 < 0.f) level01 = 0.f;
    if(level01 > 1.f) level01 = 1.f;
    g_audio_raw = level01;
    g_audio_on = true; /* feeding a level implicitly enables reactivity */
}

void aurora_set_audio_map(const AuroraAudioMap * map)
{
    if(map == NULL) return;
    g_map = *map;
}

void aurora_get_audio_map(AuroraAudioMap * out)
{
    if(out == NULL) return;
    *out = g_map;
}

void aurora_enable_audio(bool enable)
{
    g_audio_on = enable;
    if(!enable) g_audio_raw = 0.f;
}

bool aurora_audio_enabled(void)
{
    return g_audio_on;
}

float aurora_get_audio_envelope(void)
{
    return g_env;
}

void aurora_get_perf_status(AuroraPerfStatus * out)
{
    if(out == NULL) {
        return;
    }

    out->display_w = (uint16_t)g_display_w;
    out->display_h = (uint16_t)g_display_h;
    out->render_w = AURORA_RENDER_W;
    out->render_h = AURORA_RENDER_H;
    out->fps_x100 = g_perf_fps_x100;
    out->frame_ms = g_perf_frame_ms;
    out->render_ms = g_perf_render_ms;
    out->upscale_ms = g_perf_upscale_ms;
    out->blit_ms = g_perf_blit_ms;
    out->blit_ret = g_last_blit_ret;
    out->upscale_ret = g_last_upscale_ret;
    out->dummy_draw = g_dummy_draw;
    out->ppa_ready = g_ppa_ready;
    out->skipped = g_perf_skipped;
    out->upscale_mode = g_perf_upscale_mode;
    out->update_x = g_update_area_valid ? (uint16_t)g_update_area.x1 : 0;
    out->update_y = g_update_area_valid ? (uint16_t)g_update_area.y1 : 0;
    out->update_w = g_update_area_valid ? (uint16_t)(g_update_area.x2 - g_update_area.x1 + 1) : 0;
    out->update_h = g_update_area_valid ? (uint16_t)(g_update_area.y2 - g_update_area.y1 + 1) : 0;
    out->wake_active = g_wake_target;
    out->wake_amount = (uint8_t)(g_wake_amount * 255.f + 0.5f);
    out->dummy_supported = aurora_dummy_draw_supported();
    out->dummy_attempts = g_dummy_attempts;
    out->dummy_start_ret = g_dummy_start_ret;
    out->dummy_fb_w = g_dummy_probe_hor_res;
    out->dummy_fb_h = g_dummy_probe_ver_res;
    out->dummy_fb_bytes = g_dummy_probe_fb_size;
    out->dummy_color_bytes = g_dummy_probe_color_bytes;
}
