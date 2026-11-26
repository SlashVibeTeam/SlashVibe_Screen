#include "slashvibe_dashboard_lvgl_detail_surfaces.h"

void sv_dashboard_lvgl_detail_voice_render(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_dashboard_render_state_t *state,
    uint32_t now_ms)
{
    if(page == NULL || state == NULL) return;

    sv_host_voice_phase_t phase = SV_HOST_VOICE_NONE;
    switch(state->detail_voice_activity) {
    case SV_DASHBOARD_VOICE_ACTIVITY_SPEAKING:
        phase = SV_HOST_VOICE_RECORDING;
        break;
    case SV_DASHBOARD_VOICE_ACTIVITY_TRANSCRIBING:
        phase = SV_HOST_VOICE_TRANSCRIBING;
        break;
    case SV_DASHBOARD_VOICE_ACTIVITY_NONE:
    default:
        if(state->detail_voice_transcript_visible) {
            phase = SV_HOST_VOICE_TRANSCRIPT_READY;
        }
        break;
    }
    const char *transcript = state->detail_voice_transcript_visible ?
        state->workspace.voice_overlay.transcript : NULL;
    page->voice_content_height =
        sv_dashboard_lvgl_voice_panel_render(&page->voice,
                                             phase,
                                             transcript,
                                             page->config.reduced_motion,
                                             now_ms);
}
