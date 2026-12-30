#ifndef VOICE_BEAM_H
#define VOICE_BEAM_H
#include "lvgl.h"
#include "voice_beam_model.h"

/* Opaque screen-wide, 70 px high wave canvas with the shared P4 two-layer orb as a child.
 * Owned by its LVGL parent. All calls on LVGL's UI thread.
 * No internal timer: caller decides cadence (recommended 33 ms) and stops
 * calling tick while hidden. No microphone or mock audio inside the widget.
 * Returns NULL on allocation failure. Deleting parent releases all storage.
 */
lv_obj_t *voice_beam_create(lv_obj_t *parent);
/* start replays the 1.02 s V87 drop/spread; reset restores the resting orb. */
void voice_beam_start(lv_obj_t *beam);
void voice_beam_reset(lv_obj_t *beam);
void voice_beam_set_origin_x(lv_obj_t *beam, uint16_t origin_x);
/* Applies to the canvas AND its orb layers; do not set image_opa directly. */
void voice_beam_set_opacity(lv_obj_t *beam, lv_opa_t opacity);
voice_beam_phase_t voice_beam_get_phase(lv_obj_t *beam);
void voice_beam_tick(lv_obj_t *beam, uint16_t level, uint32_t elapsed_ms);
void voice_beam_set_colors(lv_obj_t *beam, const voice_beam_rgb_t colors[5],
                           voice_beam_rgb_t voice, voice_beam_rgb_t background);

#endif
