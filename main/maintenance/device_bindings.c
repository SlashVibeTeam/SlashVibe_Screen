#include "device_bindings.h"
#include "capture_bindings.h"
#include "status_bindings.h"
#include "bsp/mic_tx_usb.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "slashvibe_hall_command.h"
#include "slashvibe_mic_ota_channel.h"
#include "slashvibe_ota_display_events.h"
#include "sv_hostlink_maintenance.h"
#include "hostlink/ctl1_worker.h"
#include "display_lifecycle.h"
#include "usb_device_diag.h"
#include "sv_debug_usb.h"
#include "usb_debug_image_runtime.h"
#include "usb_ota_session_runtime.h"

#if SV_V6_SMOKE
#include "sv_smoke_runner.h"
static bool maintenance_system_busy(void) { return usb_ota_session_runtime_is_active() || sv_smoke_busy(); }
#else
#define maintenance_system_busy usb_ota_session_runtime_is_active
#endif

static bool controller_command_busy(void)
{
#if SV_V6_SMOKE
    if (sv_smoke_busy()) {
        return true;
    }
#endif
    return slashvibe_hall_command_active() || sv_ctl1_tx_command_active();
}

static bool other_update_active(void)
{
    return maintenance_system_busy() || slashvibe_mic_ota_active();
}

esp_err_t sv_device_maintenance_bindings_start(void)
{
    static const bsp_mic_tx_usb_platform_t tx = {
        .other_maintenance_active = other_update_active,
#if CONFIG_DEBUG_LOG_ENABLE || CONFIG_SLASHVIBE_TX_USB_LOG_READ
        .write_formatted = sv_debug_usb_printf,
#endif
    };
    static const sv_mic_pair_platform_t pairing = {
        .system_update_active = maintenance_system_busy,
        .controller_command_active = controller_command_busy,
    };
    static const sv_hostlink_maintenance_platform_t maintenance = {
        .set_periodic_suppressed = usb_device_diag_set_periodic_cdc_suppressed,
        .controller_command_active = controller_command_busy,
        .image_begin = usb_debug_image_runtime_begin,
        .image_write = usb_debug_image_runtime_write,
        .image_commit = usb_debug_image_runtime_commit,
        .image_clear = usb_debug_image_runtime_clear,
        .image_abort = usb_debug_image_runtime_abort,
        .image_release_for_ota = usb_debug_image_runtime_release_for_ota,
        .image_status = usb_debug_image_runtime_status,
        .set_workflow = display_lifecycle_set_workflow,
        .display_begin = sv_ota_display_begin,
        .display_progress = sv_ota_display_progress,
        .display_verifying = sv_ota_display_verifying,
        .display_query = sv_ota_display_query,
    };
    esp_err_t result = bsp_mic_tx_usb_configure_platform(&tx);
    if(result != ESP_OK) return result;
    result = sv_mic_pair_configure_platform(&pairing);
    if(result != ESP_OK) return result;
    result = sv_hostlink_maintenance_configure(&maintenance);
    if(result != ESP_OK) return result;
    result = sv_device_status_bindings_start();
    if(result != ESP_OK) return result;
    return sv_capture_bindings_start();
}
