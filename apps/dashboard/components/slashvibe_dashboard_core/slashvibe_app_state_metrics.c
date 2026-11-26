#include "slashvibe_app_state.h"

uint8_t sv_app_workspace_metric_count(const sv_app_workspace_t *workspace)
{
    if(workspace == NULL) return 0;
    return workspace->metric_count > SLASHVIBE_APP_MAX_METRICS ?
           SLASHVIBE_APP_MAX_METRICS :
           workspace->metric_count;
}

const sv_app_metric_t *sv_app_workspace_metric_at(const sv_app_workspace_t *workspace,
                                                  uint8_t index)
{
    if(index >= sv_app_workspace_metric_count(workspace)) return NULL;
    const sv_app_metric_t *metric = &workspace->metrics[index];
    return metric->has_metric ? metric : NULL;
}
