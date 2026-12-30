#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_app_state.h"
#include "slashvibe_task_recency.h"
#include "slashvibe_detail_interaction.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SV_DASHBOARD_CORE_PAGE_LIST = 0,
    SV_DASHBOARD_CORE_PAGE_DETAIL,
    SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS = 3,  /* Keep the existing page IDs. */
    SV_DASHBOARD_CORE_PAGE_COUNT,
} sv_dashboard_core_page_t;

static inline sv_dashboard_core_page_t sv_dashboard_core_page_normalize(
    sv_dashboard_core_page_t page)
{
    if(page == SV_DASHBOARD_CORE_PAGE_DETAIL || page == SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS) {
        return page;
    }
    return SV_DASHBOARD_CORE_PAGE_LIST;
}

typedef enum {
    SV_DASHBOARD_SCROLL_NONE = 0,
    SV_DASHBOARD_SCROLL_BY,
    SV_DASHBOARD_SCROLL_TOP,
    SV_DASHBOARD_SCROLL_BOTTOM,
} sv_dashboard_scroll_intent_t;

typedef enum {
    SV_DASHBOARD_DETAIL_INTENT_NONE = 0,
    SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION,
    SV_DASHBOARD_DETAIL_INTENT_OPEN_HOST_SESSION,
    SV_DASHBOARD_DETAIL_INTENT_SKIP_QUESTION,
} sv_dashboard_detail_intent_kind_t;

typedef struct {
    sv_dashboard_detail_intent_kind_t kind;
    uint8_t choices;
    uint32_t dictation_round;
    sv_host_waiting_option_kind_t option_kind;
    uint64_t task_id;
    uint64_t snapshot_sequence;
    uint64_t waiting_id;
    uint64_t option_id;
    uint32_t sequence;
} sv_dashboard_detail_intent_t;

typedef struct {
    sv_host_waiting_option_kind_t option_kind;
    uint64_t task_id;
    uint64_t snapshot_sequence;
    uint64_t waiting_id;
    uint64_t option_id;
    uint32_t sequence;
    bool pending;
} sv_dashboard_waiting_submission_t;

typedef enum {
    SV_DASHBOARD_WAITING_TRANSITION_NONE = 0,
    SV_DASHBOARD_WAITING_TRANSITION_FORWARD,
    SV_DASHBOARD_WAITING_TRANSITION_BACK,
} sv_dashboard_waiting_transition_kind_t;

typedef struct {
    sv_dashboard_waiting_transition_kind_t kind;
    uint64_t task_id;
    uint64_t source_waiting_id;
    uint64_t target_waiting_id;
    uint64_t option_id;
    uint32_t sequence;
} sv_dashboard_waiting_transition_t;

typedef struct {
    sv_app_workspace_t workspace;
    sv_task_recency_t local_recency;
    uint64_t local_attention_sequence;
    uint64_t attention_versions[SLASHVIBE_APP_MAX_TASKS];
    uint64_t attention_queue_versions[SLASHVIBE_APP_MAX_TASKS];
    uint32_t clock_ms;
    uint32_t last_input_ms;
    bool clock_initialized;
    uint64_t auto_focus_task_id;
    sv_dashboard_attention_record_t attention_records[SLASHVIBE_TASK_CATALOG_CAPACITY];
    uint64_t catalog_queue_versions[SLASHVIBE_TASK_CATALOG_CAPACITY];
    uint8_t attention_record_count;
    uint64_t return_focus_task_id;
    /* Local acknowledgement of the current READY/WAITING content, indexed by task. */
    bool attention_viewed[SLASHVIBE_APP_MAX_TASKS];
    /* 1 is most recently read; zero has no local reading history. */
    uint8_t attention_read_rank[SLASHVIBE_APP_MAX_TASKS];
    uint8_t task_source_index[SLASHVIBE_APP_MAX_TASKS];
    char voice_transcripts[SLASHVIBE_APP_MAX_TASKS][SV_APP_VOICE_TRANSCRIPT_MAX + 1U];
    slashvibe_working_history_t working_histories[SLASHVIBE_APP_MAX_TASKS];
    slashvibe_working_items_t working_items[SLASHVIBE_APP_MAX_TASKS];
    sv_dashboard_core_page_t page;
    bool token_expanded;
    uint64_t focus_task_id;
    bool focus_override_active;
    uint64_t pending_focus_task_id;
    uint64_t detail_task_id;
    sv_detail_interaction_t detail_interaction;
    /* KEY2 is ignored until this clock_ms after the first option took the
     * focus by itself; 0 once it passed or the user moved. */
    uint32_t first_focus_guard_until_ms;
    sv_detail_input_t detail_input;
    uint32_t detail_input_sequence;
    uint32_t detail_rebase_sequence;
    bool detail_input_latch_header;
    bool detail_scroll_continuous;
    sv_dashboard_detail_intent_t detail_intent;
    sv_dashboard_waiting_submission_t waiting_submission;
    sv_dashboard_waiting_transition_t waiting_transition;
    sv_dashboard_scroll_intent_t scroll_intent;
    int32_t scroll_delta;
    uint32_t scroll_intent_sequence;
    sv_app_host_platform_t host_platform;
    uint32_t revision;
} sv_dashboard_state_t;

bool sv_dashboard_state_has_unread_attention(const sv_dashboard_state_t *state,
                                            uint64_t task_id);

void sv_dashboard_state_init(sv_dashboard_state_t *state,
                             sv_app_connection_t connection);
void sv_dashboard_state_copy_workspace(sv_dashboard_state_t *state,
                                       const sv_app_workspace_t *workspace);
void sv_dashboard_state_sort_tasks(sv_dashboard_state_t *state);
void sv_dashboard_state_read_state(const sv_dashboard_state_t *state, sv_task_read_state_t *out);
uint64_t sv_dashboard_state_neighbor_task(const sv_dashboard_state_t *state, int8_t direction);
void sv_dashboard_state_mark_attention_read(sv_dashboard_state_t *state, uint8_t index);
uint64_t sv_dashboard_state_attention_version(const sv_dashboard_state_t *state, uint64_t task_id);
uint64_t sv_dashboard_state_first_unread(const sv_dashboard_state_t *state,
                                        sv_host_task_state_t group);
const sv_host_task_t *sv_dashboard_state_source_task_at(
    const sv_dashboard_state_t *state, uint8_t source_index);
/* Rebind HostIntent identity after a semantically equal Snapshot commit.
   This metadata update intentionally leaves the presentation revision alone. */
bool sv_dashboard_state_rebind_snapshot_sequence(sv_dashboard_state_t *state,
                                                 uint64_t snapshot_sequence);
uint8_t sv_dashboard_state_task_index(const sv_dashboard_state_t *state,
                                      uint64_t task_id);
uint8_t sv_dashboard_state_focus_index(const sv_dashboard_state_t *state);
uint8_t sv_dashboard_state_detail_index(const sv_dashboard_state_t *state);
/* Returns true when the platform changed; the caller publishes a revision. */
bool sv_dashboard_state_set_host_platform(sv_dashboard_state_t *state,
                                          sv_app_host_platform_t platform);
const sv_host_task_t *sv_dashboard_state_focused_task(
    const sv_dashboard_state_t *state);

#ifdef __cplusplus
}
#endif
