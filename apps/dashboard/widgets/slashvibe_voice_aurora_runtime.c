#include "slashvibe_voice_aurora_runtime.h"
#include "voice_beam.h"
#include "slashvibe_dashboard_lvgl_header_geometry.h"
#include "sv_screen_geometry.h"

/* Keep the existing composition API/config name for deployed profiles. The
 * production recording path now renders the shared beam, never aurora.c. */
typedef struct {
    lv_obj_t *parent;
    lv_obj_t *root;
    lv_obj_t *beam;
    uint32_t started_ms;
    uint32_t last_frame_ms;
    uint32_t last_slot;
    uint32_t fade_started_ms;
    uint16_t level;
    lv_opa_t opacity;
    lv_opa_t fade_from;
    bool recording;
    bool suppressed;
    bool visible;
    bool motion_enabled;
} voice_runtime_t;

static voice_runtime_t s_runtime;

static lv_obj_t *plain(lv_obj_t *parent, int y, int height)
{
    lv_obj_t *obj = lv_obj_create(parent);
    if(!obj) return NULL;
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, 0, y);
    lv_obj_set_size(obj, SV_SCREEN_VISIBLE_W, height);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    return obj;
}

static void deleted(lv_event_t *event)
{
    (void)event;
    s_runtime = (voice_runtime_t){0};
}

bool slashvibe_voice_aurora_requested(const sv_dashboard_render_state_t *state)
{
    if(!state) return false;
    const sv_app_voice_overlay_t *voice = &state->workspace.voice_overlay;
    /* LISTENING is the host's capture-open phase, not an audio/VAD threshold. */
    return voice->present &&
        (voice->phase == SV_HOST_VOICE_LISTENING ||
         voice->phase == SV_HOST_VOICE_RECORDING);
}

bool slashvibe_voice_aurora_runtime_init(lv_obj_t *parent)
{
    if(!parent) return false;
    if(s_runtime.root) return s_runtime.parent == parent;
    s_runtime.parent = parent;
    s_runtime.motion_enabled = true;
    s_runtime.root = plain(parent, 0, SV_DASHBOARD_LVGL_HEADER_H);
    if(!s_runtime.root) return false;
    lv_obj_add_event_cb(s_runtime.root, deleted, LV_EVENT_DELETE, NULL);
    lv_obj_add_flag(s_runtime.root, LV_OBJ_FLAG_HIDDEN);
    s_runtime.beam = voice_beam_create(s_runtime.root);
    if(!s_runtime.beam) goto failed;
    lv_obj_set_y(s_runtime.beam, SV_DASHBOARD_LVGL_HEADER_H - VOICE_BEAM_HEIGHT);
    const voice_beam_rgb_t colors[5] = {
        {114,255,71}, {78,175,255}, {0,255,0}, {255,61,90}, {254,230,42}};
    voice_beam_set_origin_x(s_runtime.beam, 32);
    voice_beam_set_colors(s_runtime.beam, colors,
        (voice_beam_rgb_t){114,255,71}, (voice_beam_rgb_t){20,20,20});
    voice_beam_set_opacity(s_runtime.beam, 0);
    return true;
failed:
    lv_obj_delete(s_runtime.root);
    return false;
}

void slashvibe_voice_aurora_runtime_prepare(uint32_t now_ms)
{
    /* All storage is allocated by init; startup reports allocation failure. */
    s_runtime.last_frame_ms = now_ms;
}

static void hide(void)
{
    lv_obj_add_flag(s_runtime.root, LV_OBJ_FLAG_HIDDEN);
    s_runtime.visible = false;
    s_runtime.opacity = 0;
    s_runtime.last_slot = UINT32_MAX;
    voice_beam_set_opacity(s_runtime.beam, 0);
}

void slashvibe_voice_aurora_runtime_present(
    const sv_dashboard_render_state_t *state, uint32_t now_ms)
{
    if(!s_runtime.root) return;
    /* The token column width is fixed during initialization across all pages; page switching does not change the geometry. */
    const bool recording = slashvibe_voice_aurora_requested(state);
    if(recording && !s_runtime.recording) {
        hide();
        s_runtime.started_ms = s_runtime.last_frame_ms = now_ms;
        s_runtime.level = 0;
        voice_beam_start(s_runtime.beam);
        if(!s_runtime.motion_enabled) voice_beam_tick(s_runtime.beam, 0, 1500);
    } else if(!recording && s_runtime.recording) {
        s_runtime.fade_started_ms = now_ms;
        s_runtime.last_slot = UINT32_MAX;
        s_runtime.fade_from = s_runtime.opacity;
        s_runtime.level = 0;
    }
    s_runtime.recording = recording;
    /* Match main: recording feedback is global. Page and task metadata do not
     * control visibility or define a new capture session. */
    slashvibe_voice_aurora_runtime_tick(now_ms);
}

void slashvibe_voice_aurora_runtime_set_suppressed(bool suppressed, uint32_t now_ms)
{
    if(!s_runtime.root || s_runtime.suppressed == suppressed) return;
    s_runtime.suppressed = suppressed;
    slashvibe_voice_aurora_runtime_tick(now_ms);
}

void slashvibe_voice_aurora_runtime_set_motion_enabled(bool enabled)
{
    if(!s_runtime.root || s_runtime.motion_enabled == enabled) return;
    s_runtime.motion_enabled = enabled;
    /* Reduced motion shows a static, fully spread recording indicator. */
    if(!enabled && s_runtime.recording) voice_beam_tick(s_runtime.beam, 0, 1500);
}

void slashvibe_voice_aurora_runtime_set_audio_level(float level01)
{
    if(!s_runtime.recording) return;
    if(!(level01 > 0.0f)) level01 = 0.0f; /* Includes NaN. */
    if(level01 > 1.0f) level01 = 1.0f;
    s_runtime.level = (uint16_t)(level01 * 65535.0f);
}

void slashvibe_voice_aurora_runtime_tick(uint32_t now_ms)
{
    if(!s_runtime.root) return;
    if(s_runtime.suppressed) {
        if(s_runtime.visible) hide();
        return;
    }
    const uint32_t elapsed = now_ms - (s_runtime.recording ?
        s_runtime.started_ms : s_runtime.fade_started_ms);
    if(!s_runtime.recording && elapsed >= 180) {
        if(s_runtime.visible) hide();
        return;
    }
    /* Anchor to session time, never "last callback + 33". A 15 ms P4 UI
     * callback and a 5 ms SDL callback both consume the same 33 ms frame slots.
     * Late callbacks draw only the newest slot; no catch-up rendering burst. */
    const uint32_t slot = elapsed / 33U;
    if(slot == s_runtime.last_slot && s_runtime.visible) return;
    s_runtime.last_slot = slot;
    const uint32_t frame_elapsed = slot * 33U;
    const lv_opa_t opacity = s_runtime.recording ?
        (frame_elapsed >= 140 ? 255 : frame_elapsed * 255 / 140) :
        (frame_elapsed >= 180 ? 0 : s_runtime.fade_from * (180 - frame_elapsed) / 180);
    if(!s_runtime.recording && !opacity) {
        if(s_runtime.visible) hide();
        return;
    }
    if(!s_runtime.visible) {
        lv_obj_remove_flag(s_runtime.root, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_runtime.root);
        s_runtime.visible = true;
    }
    if(opacity != s_runtime.opacity) {
        voice_beam_set_opacity(s_runtime.beam, opacity);
        s_runtime.opacity = opacity;
    }
    const uint32_t frame_ms = s_runtime.started_ms + frame_elapsed;
    if(s_runtime.recording && s_runtime.motion_enabled && frame_ms != s_runtime.last_frame_ms) {
        voice_beam_tick(s_runtime.beam, s_runtime.level, frame_ms - s_runtime.last_frame_ms);
        s_runtime.last_frame_ms = frame_ms;
    }
}
