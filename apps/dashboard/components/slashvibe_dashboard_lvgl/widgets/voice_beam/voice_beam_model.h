#ifndef VOICE_BEAM_MODEL_H
#define VOICE_BEAM_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Whole 32-column tiles; the widget crops the last columns to the screen. */
#define VOICE_BEAM_WIDTH 768
#define VOICE_BEAM_HEIGHT 70
#define VOICE_BEAM_PERIOD_MS 6500U

typedef struct { uint8_t r, g, b; } voice_beam_rgb_t;
typedef enum { VOICE_BEAM_IDLE, VOICE_BEAM_STARTING, VOICE_BEAM_LISTENING } voice_beam_phase_t;

/* Pure C state: no LVGL, audio, allocation, or platform dependency. */
typedef struct {
    uint32_t phase_ms;
    uint32_t quiet_ms;
    uint16_t level;
    bool speaking;
    voice_beam_phase_t phase;
    uint16_t start_ms;
    voice_beam_rgb_t background;
    voice_beam_rgb_t voice;
    voice_beam_rgb_t status[VOICE_BEAM_WIDTH];
    /* 1 KiB: pre-dither RGB quantization for each alpha, packed as 9/10/9 bits.
     * The 16 Bayer thresholds are applied arithmetically, not stored 16 times. */
    uint32_t glow_quantized[256];
} voice_beam_model_t;

void voice_beam_model_init(voice_beam_model_t *model);
/* Explicit recording lifecycle. Input amplitude alone never starts a session. */
void voice_beam_model_start(voice_beam_model_t *model);
void voice_beam_model_reset(voice_beam_model_t *model);
/* Five equally spaced color stops. Copied immediately; no retained pointers. */
void voice_beam_model_set_colors(voice_beam_model_t *model,
                                 const voice_beam_rgb_t colors[5],
                                 voice_beam_rgb_t voice,
                                 voice_beam_rgb_t background);
/* level=0..65535; The original input determines the threshold for speech, and the nonlinear gain only amplifies the display amplitude.
 * The mute still progresses in phase, with dt_ms representing the number of milliseconds that have passed. */
void voice_beam_model_step(voice_beam_model_t *model, uint16_t level, uint32_t dt_ms);
/* Writes only the wave/background: native-endian RGB565,
 * exactly VOICE_BEAM_WIDTH x VOICE_BEAM_HEIGHT.
 * The orb is the shared P4 LVGL image component, not part of this buffer. */
void voice_beam_model_render(const voice_beam_model_t *model, uint16_t *pixels);
void voice_beam_model_render_at_origin(const voice_beam_model_t *model,
                                       uint16_t *pixels, uint16_t origin_x);
/* Incremental renderer: rows above first_row are left untouched. Caller must
 * repaint the union of the previous/current light bounds, and all rows when
 * background colors change. HEIGHT denotes an entirely blank wave layer. */
unsigned voice_beam_model_first_row(const voice_beam_model_t *model);
void voice_beam_model_render_rows(const voice_beam_model_t *model, uint16_t *pixels,
                                  uint16_t origin_x, unsigned first_row);
/* Height in 1/256 pixel units, useful for offline validation and inspection. */
uint16_t voice_beam_model_height(const voice_beam_model_t *model, unsigned x);

#endif
