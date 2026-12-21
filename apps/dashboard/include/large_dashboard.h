#pragma once

#include "lvgl.h"
#include "slashvibe_app_state.h"
#include "slashvibe_detail_interaction.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LARGE_DASHBOARD_PAGE_LIST = 0,
    LARGE_DASHBOARD_PAGE_DETAIL,
    LARGE_DASHBOARD_PAGE_TOKEN,
    LARGE_DASHBOARD_PAGE_DIAGNOSTICS = 4,  /* Keep the existing page IDs. */
    LARGE_DASHBOARD_PAGE_COUNT,
} large_dashboard_page_t;

typedef enum {
    LARGE_DASHBOARD_FOCUS_WINDOW_UNAVAILABLE = 0,
    LARGE_DASHBOARD_FOCUS_WINDOW_SHIFTED,
    LARGE_DASHBOARD_FOCUS_WINDOW_GLOBAL_BOUNDARY,
} large_dashboard_focus_window_result_t;

typedef struct {
    uint8_t focus_index;
    int32_t selection_y;
    bool selection_transfer_active;
    uint16_t focus_progress_q16;
    uint16_t page_progress_q16;
    uint8_t logical_controller_count;
    uint8_t animated_node_count;
    uint64_t motion_digest;
} large_dashboard_motion_inspection_t;

typedef large_dashboard_focus_window_result_t
(*large_dashboard_focus_window_request_t)(
    uint64_t current_task_id,
    int8_t direction,
    uint64_t *out_target_task_id,
    void *user_ctx);
typedef bool (*large_dashboard_focus_target_request_t)(
    uint64_t task_id, const sv_task_read_state_t *reading, const sv_app_workspace_t **out_workspace, void *user_ctx);
void large_dashboard_set_focus_target_request(
    large_dashboard_focus_target_request_t request, void *user_ctx);

bool large_dashboard_create(lv_obj_t *parent);
void large_dashboard_set_focus_window_request(
    large_dashboard_focus_window_request_t request,
    void *user_ctx);
void large_dashboard_set_workspace(const sv_app_workspace_t *workspace);
bool large_dashboard_rebind_snapshot_sequence(uint64_t snapshot_sequence);
void large_dashboard_tick(uint32_t now_ms);
void large_dashboard_stop_animations(void);
void large_dashboard_set_page(large_dashboard_page_t page);
void large_dashboard_next_page(void);
void large_dashboard_prev_page(void);
large_dashboard_page_t large_dashboard_get_page(void);
const char *large_dashboard_page_name(large_dashboard_page_t page);
void large_dashboard_focus_next(void);
void large_dashboard_focus_prev(void);
void large_dashboard_focus_set(uint8_t index);
uint8_t large_dashboard_get_focus(void);
uint8_t large_dashboard_get_count(void);
const sv_host_task_t *large_dashboard_get_task(uint8_t index);
/* UI task only. The task list and its focused task, or false before the
 * Dashboard is ready. The pointer is valid until the next Dashboard call. */
bool large_dashboard_get_workspace(const sv_app_workspace_t **out_workspace,
                                   uint64_t *out_focus_task_id);
void large_dashboard_open_detail(void);
void large_dashboard_scroll_by(int32_t delta_y);
void large_dashboard_scroll_to_top(void);
void large_dashboard_scroll_to_bottom(void);
int32_t large_dashboard_get_scroll_y(void);
bool large_dashboard_get_detail_interaction(sv_detail_interaction_t *out_interaction);
bool large_dashboard_get_detail_history_inspection(uint8_t *out_count,
                                                    int8_t *out_active_index);
bool large_dashboard_get_motion_inspection(
    large_dashboard_motion_inspection_t *out_inspection);
bool large_dashboard_handle_key(uint32_t key);
bool large_dashboard_handle_send(void);
/* UI task only. Emits a bounded skip intent for a capable Waiting request. */
bool large_dashboard_handle_skip(void);
/* UI task only. KEY4 ends an open Mac session through RETURN and keeps the same Detail; the
 * application then opens the plugin switcher when the host listed plugins. Returns true when
 * a session ended and the update was presented, false when no Mac session was open or
 * presenting failed. */
bool large_dashboard_handle_source_switch(void);
bool large_dashboard_start_joystick_hold(uint32_t physical_key);
bool large_dashboard_start_joystick_hold_at(uint32_t physical_key, uint32_t sample_ms, bool has_time);
void large_dashboard_stop_joystick_hold(void);
void large_dashboard_cancel_held_inputs(void);

#ifdef __cplusplus
}
#endif
