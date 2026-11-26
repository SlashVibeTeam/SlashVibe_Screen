#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_dashboard_render_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Historical API/config name retained for deployed profiles. This runtime uses
 * the shared recording beam. Call only from the LVGL UI task. Capture phase
 * opens a session; amplitude and repeated snapshots never restart the intro. */
bool slashvibe_voice_aurora_requested(
    const sv_dashboard_render_state_t *state);
bool slashvibe_voice_aurora_runtime_init(lv_obj_t *parent);
void slashvibe_voice_aurora_runtime_prepare(uint32_t now_ms);
void slashvibe_voice_aurora_runtime_present(
    const sv_dashboard_render_state_t *state,
    uint32_t now_ms);
void slashvibe_voice_aurora_runtime_set_suppressed(bool suppressed,
                                                   uint32_t now_ms);
void slashvibe_voice_aurora_runtime_set_motion_enabled(bool enabled);
void slashvibe_voice_aurora_runtime_set_audio_level(float level01);
void slashvibe_voice_aurora_runtime_tick(uint32_t now_ms);

#ifdef __cplusplus
}
#endif
