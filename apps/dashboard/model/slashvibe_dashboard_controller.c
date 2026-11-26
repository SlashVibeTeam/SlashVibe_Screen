#include "slashvibe_dashboard_controller.h"

#include <string.h>

#include "slashvibe_feedback_runtime.h"
#include "slashvibe_settings_service.h"
#include "slashvibe_task_feedback.h"

static void refresh_joystick_mapping(sv_dashboard_controller_t *controller)
{
    sv_settings_t snapshot;
    if(sv_settings_service_get_with_timeout(&snapshot, 0U)) {
        controller->joystick_mapping.transform = (sv_joystick_transform_t)snapshot.joystick_transform;
    }
}

void sv_dashboard_controller_init(sv_dashboard_controller_t *controller)
{
    if(controller == NULL) return;

    memset(controller, 0, sizeof(*controller));
    sv_joystick_mapping_init(&controller->joystick_mapping);
    refresh_joystick_mapping(controller);
    sv_feedback_service_init(&controller->feedback);
    sv_diagnostics_runtime_init(&controller->diagnostics_runtime);
}

void sv_dashboard_controller_set_action_sink(
    sv_dashboard_controller_t *controller,
    bool (*action_sink)(const sv_dashboard_action_t *action, void *user_ctx),
    void *user_ctx)
{
    if(controller == NULL) return;
    controller->action_sink = action_sink;
    controller->action_sink_ctx = user_ctx;
}

void sv_dashboard_controller_observe_workspace(
    sv_dashboard_controller_t *controller,
    const sv_app_workspace_t *workspace)
{
    if(controller == NULL || workspace == NULL) return;

    sv_dashboard_feedback_observe(controller, workspace);
}

void sv_dashboard_controller_tick(sv_dashboard_controller_t *controller, uint32_t now_ms)
{
    (void)now_ms;
    if(controller == NULL) return;
    refresh_joystick_mapping(controller);
    sv_feedback_runtime_process(&controller->feedback);
}

bool sv_dashboard_controller_tick_diagnostics(
    sv_dashboard_controller_t *controller,
    uint32_t now_ms)
{
    return controller != NULL &&
           sv_diagnostics_runtime_tick(&controller->diagnostics_runtime,
                                       now_ms);
}

const sv_diagnostics_projection_t *sv_dashboard_controller_diagnostics(
    const sv_dashboard_controller_t *controller)
{
    return controller != NULL ?
        sv_diagnostics_runtime_projection(&controller->diagnostics_runtime) :
        NULL;
}
