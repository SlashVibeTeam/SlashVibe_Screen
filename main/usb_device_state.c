#include "usb_device_state.h"

#include "bsp/usb_device.h"
#include <stdatomic.h>

/* This file only retains the readiness markers and queries the BSP status. It does not possess the USB physical status. */
static atomic_bool s_main_display_started;
static atomic_bool s_ui_runtime_started;
static bsp_usb_device_status_t physical_status(void)
{
    bsp_usb_device_status_t status;
    bsp_usb_device_get_status(&status);
    return status;
}
bool usb_device_state_is_tinyusb_installed(void) { return physical_status().tinyusb_installed; }
bool usb_device_state_is_cdc_connected(void) { return physical_status().cdc_connected; }
bool usb_device_state_is_main_display_started(void)
{
    return s_main_display_started;
}

void usb_device_state_notify_main_display_started(void)
{
    s_main_display_started = true;
}

bool usb_device_state_is_ui_runtime_started(void)
{
    return s_ui_runtime_started;
}

void usb_device_state_notify_ui_runtime_started(void)
{
    s_ui_runtime_started = true;
}
