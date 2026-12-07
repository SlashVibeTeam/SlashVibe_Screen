#include "bsp/usb_device.h"
#include "sv_streaming.h"
#include "hostlink/transport_bindings.h"

#include <stdint.h>

#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"

#include "sv_app.h"
#include "usb_cdc_runtime.h"
#include "hostlink/cdc_bindings.h"
#include "bsp/usb_audio.h"
#include "usb_mic_input.h"
#include "usb_device_state.h"
#include "usb_ota_session_runtime.h"

static const char *TAG = "usb_transport";

static void usb_device_transport_event_cb(bsp_usb_device_event_t event, void *arg)
{
    (void)arg;

    switch (event) {
    case BSP_USB_DEVICE_ATTACHED:
        /* A bus reset can reconfigure the device without an unmount notification. */
        sv_streaming_usb_session_reset();
        usb_audio_runtime_reset();
        ESP_LOGI(TAG, "USB mounted by host");
        break;
    case BSP_USB_DEVICE_DETACHED:
        sv_streaming_usb_session_reset();
        usb_audio_runtime_reset();
        ESP_LOGI(TAG, "USB unmounted");
        break;
#ifdef CONFIG_TINYUSB_SUSPEND_CALLBACK
    case BSP_USB_DEVICE_SUSPENDED:
        usb_audio_runtime_suspend(true);
        usb_cdc_runtime_notify_suspended(true);
        ESP_LOGI(TAG, "USB suspended; preserving HostLink display");
        break;
#endif
#ifdef CONFIG_TINYUSB_RESUME_CALLBACK
    case BSP_USB_DEVICE_RESUMED:
        usb_audio_runtime_suspend(false);
        usb_cdc_runtime_notify_suspended(false);
        ESP_LOGI(TAG, "USB resumed; observing fresh HostLink activity");
        break;
#endif
    default:
        break;
    }
}

esp_err_t usb_device_transport_runtime_start_early_usb(void)
{
    if(usb_device_state_is_tinyusb_installed()) {
        return ESP_OK;
    }

    ESP_RETURN_ON_ERROR(bsp_usb_device_prepare(), TAG, "CDC writer init failed");

    ESP_LOGI(TAG, "Installing TinyUSB CDC diagnostic device");
    ESP_RETURN_ON_ERROR(sv_hostlink_cdc_prepare(sv_selected_app.hostlink),
                        TAG, "bind communication interfaces failed");
    ESP_RETURN_ON_ERROR(sv_hostlink_cdc_start(),
                        TAG,
                        "start CDC RX worker failed");

#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
    ESP_RETURN_ON_ERROR(usb_mic_input_start(usb_ota_session_runtime_is_active), TAG, "initialize UAC before enumeration");
#endif
    bsp_usb_vendor_bind(sv_streaming_receive);
    esp_err_t ret = bsp_usb_device_start(usb_device_transport_event_cb, NULL);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "TinyUSB install failed: %s", esp_err_to_name(ret));
        return ret;
    }
    ESP_LOGI(TAG, "TinyUSB CDC device installed");
    usb_ota_session_runtime_report_boot_state();
    return ESP_OK;
}

esp_err_t usb_device_transport_runtime_enable_hostlink(void)
{
    if(!usb_device_state_is_tinyusb_installed()) return ESP_ERR_INVALID_STATE;
    return usb_cdc_runtime_request_hostlink_enable();
}
