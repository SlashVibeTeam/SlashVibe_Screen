#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_dashboard_controller.h"
#include "slashvibe_dashboard_render_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sv_dashboard_lvgl_adapter sv_dashboard_lvgl_adapter_t;

typedef struct {
    uint32_t last_render_revision;
    uint32_t last_detail_intent_sequence;
    uint32_t failed_detail_intent_sequence;
    uint32_t last_motion_frame_ms;
    large_dashboard_page_t last_page;
    sv_dashboard_lvgl_adapter_t *shared_adapter;
    bool has_render_revision;
    bool has_detail_intent_sequence;
    bool has_failed_detail_intent;
    bool detail_intent_failure_reported;
    bool has_motion_frame;
} sv_dashboard_ui_executor_t;

bool sv_dashboard_ui_executor_init_shared(
    sv_dashboard_ui_executor_t *executor,
    sv_dashboard_lvgl_adapter_t *adapter);
bool sv_dashboard_ui_executor_apply(sv_dashboard_ui_executor_t *executor,
                                    sv_dashboard_controller_t *controller,
                                    const sv_dashboard_render_state_t *render_state);
void sv_dashboard_ui_executor_tick(sv_dashboard_ui_executor_t *executor,
                                   sv_dashboard_controller_t *controller,
                                   const sv_dashboard_render_state_t *render_state,
                                   uint32_t now_ms);
void sv_dashboard_ui_executor_stop_animations(
    sv_dashboard_ui_executor_t *executor);
bool sv_dashboard_ui_executor_get_detail_bounds(
    sv_dashboard_ui_executor_t *executor,
    const sv_dashboard_controller_t *controller,
    sv_detail_interaction_bounds_t *bounds);
bool sv_dashboard_ui_executor_take_detail_history_rebase(
    sv_dashboard_ui_executor_t *executor,
    int32_t *out_delta_y);
bool sv_dashboard_ui_executor_detail_input_blocked(
    const sv_dashboard_ui_executor_t *executor);
bool sv_dashboard_ui_executor_take_detail_intent_failure(
    sv_dashboard_ui_executor_t *executor,
    uint32_t *out_sequence);
int32_t sv_dashboard_ui_executor_list_scroll_y(
    const sv_dashboard_ui_executor_t *executor,
    const sv_dashboard_controller_t *controller);

#ifdef __cplusplus
}
#endif
