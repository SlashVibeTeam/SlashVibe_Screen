#include "lifecycle_bindings.h"
#include "display_lifecycle.h"
#include "slashvibe_boot_health.h"
#include <string.h>

static void read_health(void *context, display_lifecycle_health_t *out)
{
    (void)context;
    sv_boot_health_status_t status = {0};
    sv_boot_health_get_status(&status);
    *out = (display_lifecycle_health_t){
        .initialized = status.initialized,
        .pending_verify = status.pending_verify,
        .running_valid = status.running_state != NULL && strcmp(status.running_state, "valid") == 0,
    };
}

static bool recovery_notice_pending(void *context)
{
    (void)context;
    return sv_boot_health_recovery_notice_pending();
}

static esp_err_t acknowledge_recovery_notice(void *context)
{
    (void)context;
    return sv_boot_health_acknowledge_recovery_notice();
}

esp_err_t sv_display_lifecycle_configure(lv_display_t *display)
{
    const display_lifecycle_ops_t ops = {
        .read_health = read_health,
        .recovery_notice_pending = recovery_notice_pending,
        .acknowledge_recovery_notice = acknowledge_recovery_notice,
    };
    return display_lifecycle_init(display, &ops);
}
