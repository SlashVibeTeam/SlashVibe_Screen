#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t usb_device_transport_runtime_start_early_usb(void);
esp_err_t usb_device_transport_runtime_enable_hostlink(void);

#ifdef __cplusplus
}
#endif
