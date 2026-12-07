#include "boot_health_bindings.h"
#include "slashvibe_ui_resource_health.h"
#include "slashvibe_boot_health.h"
#include "usb_device_state.h"

static void read_readiness(sv_boot_health_readiness_t *out, void *context)
{
    (void)context;
    *out = (sv_boot_health_readiness_t){
        .main_display_started = usb_device_state_is_main_display_started(),
        .ui_runtime_started = usb_device_state_is_ui_runtime_started(),
        .tinyusb_installed = usb_device_state_is_tinyusb_installed(),
        .embedded_ui_ready = sv_ui_resource_health_snapshot().ready,
    };
}

esp_err_t sv_boot_health_platform_init(void)
{
    const sv_boot_health_platform_t platform = {
        .read_readiness = read_readiness,
    };
    return sv_boot_health_init(&platform);
}
