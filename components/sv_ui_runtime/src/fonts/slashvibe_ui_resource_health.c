#include "slashvibe_ui_resource_health.h"

#include <stddef.h>
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
static portMUX_TYPE s_health_mux = portMUX_INITIALIZER_UNLOCKED;
#define HEALTH_LOCK() portENTER_CRITICAL(&s_health_mux)
#define HEALTH_UNLOCK() portEXIT_CRITICAL(&s_health_mux)
#else
#define HEALTH_LOCK() ((void)0)
#define HEALTH_UNLOCK() ((void)0)
#endif

static sv_ui_resource_health_t s_health = {
    .ready = false,
    .latin_fallback = true,
    .reason = SV_UI_RESOURCE_HEALTH_NOT_CHECKED,
    .partition = "unavailable",
};

const char *sv_ui_resource_health_reason_name(
    sv_ui_resource_health_reason_t reason)
{
    switch(reason) {
        case SV_UI_RESOURCE_HEALTH_READY: return "ready";
        case SV_UI_RESOURCE_HEALTH_PARTITION_UNAVAILABLE:
            return "partition_unavailable";
        case SV_UI_RESOURCE_HEALTH_MANIFEST_INCOMPATIBLE:
            return "manifest_incompatible";
        case SV_UI_RESOURCE_HEALTH_REQUIRED_FONT_MISSING:
            return "required_font_missing";
        case SV_UI_RESOURCE_HEALTH_NOT_CHECKED:
        default: return "not_checked";
    }
}

sv_ui_resource_health_t sv_ui_resource_health_snapshot(void)
{
    HEALTH_LOCK();
    sv_ui_resource_health_t result = s_health;
    HEALTH_UNLOCK();
    return result;
}

void sv_ui_resource_health_set(sv_ui_resource_health_reason_t reason,
                               const char *partition)
{
    HEALTH_LOCK();
    s_health.ready = reason == SV_UI_RESOURCE_HEALTH_READY;
    s_health.latin_fallback = !s_health.ready;
    s_health.reason = reason;
    s_health.partition = partition != NULL ? partition : "unavailable";
    HEALTH_UNLOCK();
}

void sv_ui_resource_health_apply_loader_result(
    sv_ui_resource_health_reason_t result, const char *partition)
{
    sv_ui_resource_health_set(result, partition);
}
