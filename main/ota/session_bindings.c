#include "session_bindings.h"
#include "usb_ota_session_runtime.h"
#include "usb_device_diag.h"
#include "slashvibe_mic_ota_channel.h"

#if SV_V6_SMOKE
#include "sv_smoke_runner.h"
static bool external_update_active(void)
{
    return slashvibe_mic_ota_active() || sv_smoke_busy();
}
#endif

esp_err_t sv_ota_session_platform_start(void)
{
    const sv_ota_session_platform_t platform = {
        .write_line = usb_device_diag_ota_log,
        .write_formatted = usb_device_diag_ota_logf,
#if SV_V6_SMOKE
        .external_update_active = external_update_active,
#else
        .external_update_active = slashvibe_mic_ota_active,
#endif
    };
    return usb_ota_session_runtime_init(&platform);
}
