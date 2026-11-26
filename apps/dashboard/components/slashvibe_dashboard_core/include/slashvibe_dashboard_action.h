#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_dashboard_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SV_DASHBOARD_ACTION_SNAPSHOT_CHANGED = 0,
    SV_DASHBOARD_ACTION_SET_PAGE,
    SV_DASHBOARD_ACTION_FOCUS_NEXT,
    SV_DASHBOARD_ACTION_FOCUS_PREV,
    SV_DASHBOARD_ACTION_LIST_UP,
    SV_DASHBOARD_ACTION_FOCUS_SET,
    SV_DASHBOARD_ACTION_FOCUS_WINDOW_TARGET,
    SV_DASHBOARD_ACTION_OPEN_DETAIL,
    SV_DASHBOARD_ACTION_BACK,
    SV_DASHBOARD_ACTION_TOKEN_EXPAND,
    SV_DASHBOARD_ACTION_TOKEN_COLLAPSE,
    SV_DASHBOARD_ACTION_SCROLL_BY,
    SV_DASHBOARD_ACTION_SCROLL_TOP,
    SV_DASHBOARD_ACTION_SCROLL_BOTTOM,
    SV_DASHBOARD_ACTION_DETAIL_INPUT,
    SV_DASHBOARD_ACTION_DETAIL_SCROLL_BY,
    SV_DASHBOARD_ACTION_DETAIL_HISTORY_REBASE,
    SV_DASHBOARD_ACTION_DETAIL_BOUNDS_CHANGED,
    SV_DASHBOARD_ACTION_DETAIL_INTENT_REJECTED,
    SV_DASHBOARD_ACTION_FOCUS_GLOBAL_TARGET,
    SV_DASHBOARD_ACTION_TICK,
    SV_DASHBOARD_ACTION_USER_ACTIVITY,
} sv_dashboard_action_kind_t;

typedef struct {
    sv_detail_input_t input;
    sv_detail_interaction_bounds_t bounds;
} sv_dashboard_detail_input_action_t;

typedef struct {
    int32_t delta_y;
    sv_detail_interaction_bounds_t bounds;
} sv_dashboard_detail_scroll_action_t;

typedef struct {
    sv_dashboard_action_kind_t kind;
    union {
        const sv_app_workspace_t *workspace;
        sv_dashboard_core_page_t page;
        uint8_t focus_index;
        uint32_t now_ms;
        uint64_t focus_task_id;
        bool viewport_at_top;
        int32_t scroll_delta;
        sv_dashboard_detail_input_action_t detail_input;
        sv_dashboard_detail_scroll_action_t detail_scroll;
        sv_detail_interaction_bounds_t detail_bounds;
        uint32_t detail_intent_sequence;
    } value;
} sv_dashboard_action_t;

sv_dashboard_action_t sv_dashboard_action_snapshot(
    const sv_app_workspace_t *workspace);
sv_dashboard_action_t sv_dashboard_action_set_page(
    sv_dashboard_core_page_t page);
sv_dashboard_action_t sv_dashboard_action_focus_set(uint8_t index);
sv_dashboard_action_t sv_dashboard_action_focus_window_target(uint64_t task_id);
sv_dashboard_action_t sv_dashboard_action_list_up(bool viewport_at_top);
sv_dashboard_action_t sv_dashboard_action_simple(sv_dashboard_action_kind_t kind);
sv_dashboard_action_t sv_dashboard_action_scroll(int32_t intent);
sv_dashboard_action_t sv_dashboard_action_detail_input(
    sv_detail_input_t input,
    sv_detail_interaction_bounds_t bounds);
sv_dashboard_action_t sv_dashboard_action_detail_scroll(
    int32_t delta_y,
    sv_detail_interaction_bounds_t bounds);
sv_dashboard_action_t sv_dashboard_action_detail_history_rebase(
    int32_t delta_y,
    sv_detail_interaction_bounds_t bounds);
sv_dashboard_action_t sv_dashboard_action_detail_bounds_changed(
    sv_detail_interaction_bounds_t bounds);
sv_dashboard_action_t sv_dashboard_action_detail_intent_rejected(
    uint32_t sequence);
bool sv_dashboard_reduce(sv_dashboard_state_t *state,
                         const sv_dashboard_action_t *action);

#ifdef __cplusplus
}
#endif
