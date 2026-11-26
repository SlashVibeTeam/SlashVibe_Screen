#include "resource_readiness.h"
#include "slashvibe_ui_resource_health.h"
#include <string.h>

bool sv_ota_resources_ready(const char *partition, void *context)
{
    (void)context;
    const sv_ui_resource_health_t health = sv_ui_resource_health_snapshot();
    return partition != NULL && health.ready && health.partition != NULL &&
           strcmp(health.partition, partition) == 0;
}
