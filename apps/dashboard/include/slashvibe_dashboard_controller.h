#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "large_dashboard.h"
#include "slashvibe_app_state.h"
#include "slashvibe_dashboard_action.h"
#include "slashvibe_diagnostics_runtime.h"
#include "slashvibe_feedback_service.h"
#include "slashvibe_joystick_mapping.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    sv_diagnostics_runtime_t diagnostics_runtime;
    sv_joystick_mapping_t joystick_mapping;
    sv_feedback_service_t feedback;
    bool (*action_sink)(const sv_dashboard_action_t *action, void *user_ctx);
    void *action_sink_ctx;
    uint64_t pending_host_session_task_id;
    uint64_t pending_host_session_snapshot_sequence;
    uint64_t pending_host_session_waiting_id;
    uint32_t open_started_ms;
    uint32_t open_sequence;
    bool host_session_return_pending;
} sv_dashboard_controller_t;

void sv_dashboard_controller_init(sv_dashboard_controller_t *controller);
void sv_dashboard_controller_set_action_sink(
    sv_dashboard_controller_t *controller,
    bool (*action_sink)(const sv_dashboard_action_t *action, void *user_ctx),
    void *user_ctx);
void sv_dashboard_controller_observe_workspace(
    sv_dashboard_controller_t *controller,
    const sv_app_workspace_t *workspace);
void sv_dashboard_controller_tick(sv_dashboard_controller_t *controller, uint32_t now_ms);
bool sv_dashboard_controller_tick_diagnostics(
    sv_dashboard_controller_t *controller,
    uint32_t now_ms);
const sv_diagnostics_projection_t *sv_dashboard_controller_diagnostics(
    const sv_dashboard_controller_t *controller);
bool sv_dashboard_controller_execute_detail_intent(
    sv_dashboard_controller_t *controller,
    const sv_dashboard_detail_intent_t *intent);
void sv_dashboard_controller_request_host_session_return(
    sv_dashboard_controller_t *controller);

#ifdef __cplusplus
}
#endif
