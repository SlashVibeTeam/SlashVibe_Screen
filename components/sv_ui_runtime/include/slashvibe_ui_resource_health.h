#pragma once

#include <stdbool.h>

typedef enum {
    SV_UI_RESOURCE_HEALTH_NOT_CHECKED = 0,
    SV_UI_RESOURCE_HEALTH_READY,
    SV_UI_RESOURCE_HEALTH_PARTITION_UNAVAILABLE,
    SV_UI_RESOURCE_HEALTH_MANIFEST_INCOMPATIBLE,
    SV_UI_RESOURCE_HEALTH_REQUIRED_FONT_MISSING,
} sv_ui_resource_health_reason_t;

typedef struct {
    bool ready;
    bool latin_fallback;
    sv_ui_resource_health_reason_t reason;
    const char *partition;
} sv_ui_resource_health_t;

const char *sv_ui_resource_health_reason_name(
    sv_ui_resource_health_reason_t reason);
sv_ui_resource_health_t sv_ui_resource_health_snapshot(void);
void sv_ui_resource_health_set(sv_ui_resource_health_reason_t reason,
                               const char *partition);
void sv_ui_resource_health_apply_loader_result(
    sv_ui_resource_health_reason_t result, const char *partition);
