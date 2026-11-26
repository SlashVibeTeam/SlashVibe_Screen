#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

bool usb_device_state_is_tinyusb_installed(void);
bool usb_device_state_is_cdc_connected(void);
bool usb_device_state_is_main_display_started(void);
void usb_device_state_notify_main_display_started(void);
bool usb_device_state_is_ui_runtime_started(void);
void usb_device_state_notify_ui_runtime_started(void);

#ifdef __cplusplus
}
#endif
