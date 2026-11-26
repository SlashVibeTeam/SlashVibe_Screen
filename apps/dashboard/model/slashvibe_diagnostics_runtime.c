#include "slashvibe_diagnostics_runtime.h"

#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "slashvibe_hostlink.h"
#include "slashvibe_hostlink_state.h"
#include "slashvibe_perf_tools.h"

enum { SV_DIAGNOSTICS_REFRESH_MS = 250U };

static void refresh(sv_diagnostics_runtime_t *runtime)
{
    sv_perf_overlay_status_t perf = {0};
    sv_perf_overlay_get_status(&perf);
    snprintf(runtime->projection.frame,
             sizeof(runtime->projection.frame),
             "%lu.%lu fps / %lu.%lums",
             (unsigned long)(perf.fps10 / 10U),
             (unsigned long)(perf.fps10 % 10U),
             (unsigned long)(perf.avg_ms10 / 10U),
             (unsigned long)(perf.avg_ms10 % 10U));

    slashvibe_hostlink_status_t status;
    if(slashvibe_hostlink_get_cards_status_with_timeout(NULL, 0U, &status)) {
        snprintf(runtime->projection.hostlink,
                 sizeof(runtime->projection.hostlink),
                 "%s",
                 slashvibe_hostlink_status_name(status));
    } else if(runtime->projection.hostlink[0] == '\0') {
        snprintf(runtime->projection.hostlink,
                 sizeof(runtime->projection.hostlink),
                 "unknown/busy");
    }

    slashvibe_hostlink_runtime_stats_t stats = {0};
    slashvibe_hostlink_get_runtime_stats(&stats);
    snprintf(runtime->projection.snapshot,
             sizeof(runtime->projection.snapshot),
             "seq %llu",
             (unsigned long long)stats.last_snapshot_sequence);
    snprintf(runtime->projection.rx_activity,
             sizeof(runtime->projection.rx_activity),
             "%lu frames / %lums",
             (unsigned long)stats.snapshot_complete_count,
             (unsigned long)stats.last_snapshot_ms);
    snprintf(runtime->projection.errors,
             sizeof(runtime->projection.errors),
             "%lu parse / %lu crc",
             (unsigned long)stats.snapshot_parse_error_count,
             (unsigned long)stats.crc_error_count);

    const esp_app_desc_t *app = esp_app_get_description();
    snprintf(runtime->projection.firmware,
             sizeof(runtime->projection.firmware),
             "v%.12s",
             app != NULL ? app->version : "unknown");
    ++runtime->projection.revision;
}

void sv_diagnostics_runtime_init(sv_diagnostics_runtime_t *runtime)
{
    if(runtime == NULL) return;
    memset(runtime, 0, sizeof(*runtime));
    refresh(runtime);
}

bool sv_diagnostics_runtime_tick(sv_diagnostics_runtime_t *runtime,
                                 uint32_t now_ms)
{
    if(runtime == NULL ||
       (uint32_t)(now_ms - runtime->last_refresh_ms) <
           SV_DIAGNOSTICS_REFRESH_MS) {
        return false;
    }
    runtime->last_refresh_ms = now_ms;
    refresh(runtime);
    return true;
}

const sv_diagnostics_projection_t *sv_diagnostics_runtime_projection(
    const sv_diagnostics_runtime_t *runtime)
{
    return runtime != NULL ? &runtime->projection : NULL;
}
