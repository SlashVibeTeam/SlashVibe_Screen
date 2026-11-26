#include "slashvibe_app_state.h"

#include <string.h>

void sv_app_workspace_reset(sv_app_workspace_t *workspace, sv_app_connection_t connection)
{
    if(workspace == NULL) return;
    memset(workspace, 0, sizeof(*workspace));
    workspace->connection = connection;
    workspace->selected_index = 0xFF;
}

bool sv_app_workspace_has_tasks(const sv_app_workspace_t *workspace)
{
    return workspace != NULL &&
           workspace->connection == SV_APP_CONNECTION_READY &&
           workspace->has_tasks &&
           workspace->count > 0;
}

uint8_t sv_app_workspace_count(const sv_app_workspace_t *workspace)
{
    if(!sv_app_workspace_has_tasks(workspace)) return 0;
    return workspace->count > SLASHVIBE_APP_MAX_TASKS ? SLASHVIBE_APP_MAX_TASKS : workspace->count;
}

uint8_t sv_app_workspace_selected_index(const sv_app_workspace_t *workspace)
{
    uint8_t count = sv_app_workspace_count(workspace);
    if(count == 0) return 0xFF;
    return workspace->selected_index < count ? workspace->selected_index : 0;
}

const sv_host_task_t *sv_app_workspace_task_at(const sv_app_workspace_t *workspace,
                                              uint8_t index)
{
    if(index >= sv_app_workspace_count(workspace)) return NULL;
    return &workspace->tasks[index];
}

bool sv_app_workspace_set_task(sv_app_workspace_t *workspace,
                               uint8_t index,
                               const sv_host_task_t *task)
{
    if(workspace == NULL || index >= sv_app_workspace_count(workspace)) return false;

    if(task != NULL) {
        workspace->tasks[index] = *task;
    } else {
        memset(&workspace->tasks[index], 0, sizeof(workspace->tasks[index]));
    }
    return true;
}

uint8_t sv_app_workspace_set_task_snapshot(sv_app_workspace_t *workspace,
                                           uint8_t count,
                                           uint8_t selected_index,
                                           uint64_t sequence,
                                           uint32_t last_update_ms)
{
    if(workspace == NULL) return 0;

    uint8_t normalized_count = count > SLASHVIBE_APP_MAX_TASKS ? SLASHVIBE_APP_MAX_TASKS : count;
    workspace->has_tasks = normalized_count > 0;
    workspace->count = normalized_count;
    workspace->selected_index = normalized_count > 0 ?
                                (selected_index < normalized_count ? selected_index : 0) :
                                0xFF;
    workspace->sequence = sequence;
    workspace->last_update_ms = last_update_ms;
    return normalized_count;
}
