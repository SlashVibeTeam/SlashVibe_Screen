#pragma once

#include "slashvibe_dashboard_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SV_DASHBOARD_VOICE_ACTIVITY_NONE = 0,
    SV_DASHBOARD_VOICE_ACTIVITY_SPEAKING,
    SV_DASHBOARD_VOICE_ACTIVITY_TRANSCRIBING,
} sv_dashboard_voice_activity_t;

typedef struct {
    sv_app_workspace_t workspace;
    /* The render projection owns the visible Detail document only.  Mission
       rows consume inline task summaries; duplicating every task's document
       on each UI action made PSRAM traffic scale with the whole workspace. */
    char detail_voice_transcript[SV_APP_VOICE_TRANSCRIPT_MAX + 1U];
    slashvibe_working_history_t detail_working_history;
    slashvibe_working_items_t detail_working_items;
    sv_dashboard_core_page_t page;
    bool token_expanded;
    bool has_tasks;
    uint8_t focus_index;
    uint8_t detail_index;
    uint64_t focus_task_id;
    uint64_t detail_task_id;
    sv_dashboard_voice_activity_t global_voice_activity;
    sv_dashboard_voice_activity_t detail_voice_activity;
    bool detail_voice_visible;
    bool detail_voice_transcript_visible;
    sv_detail_interaction_t detail_interaction;
    sv_detail_input_t detail_input;
    uint32_t detail_input_sequence;
    uint32_t detail_rebase_sequence;
    bool detail_input_latch_header;
    bool detail_scroll_continuous;
    sv_dashboard_detail_intent_t detail_intent;
    sv_dashboard_waiting_transition_t waiting_transition;
    sv_dashboard_scroll_intent_t scroll_intent;
    int32_t scroll_delta;
    uint32_t scroll_intent_sequence;
    sv_app_host_platform_t host_platform;
    uint32_t revision;
} sv_dashboard_render_state_t;

void sv_dashboard_render_state_init(sv_dashboard_render_state_t *render_state);
void sv_dashboard_render_state_copy_workspace(
    sv_dashboard_render_state_t *render_state,
    const sv_app_workspace_t *workspace,
    uint64_t detail_task_id);

#ifdef __cplusplus
}
#endif
