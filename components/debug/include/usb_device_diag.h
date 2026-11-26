#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#if CONFIG_DEBUG_LOG_ENABLE
void usb_device_diag_local(const char *fmt, ...);
#else
static inline void usb_device_diag_local(const char *fmt, ...) { (void)fmt; }
#endif
void usb_device_diag_ota_log(const char *line);
void usb_device_diag_ota_logf(const char *format, ...);
void usb_device_diag_set_periodic_cdc_suppressed(bool suppressed);
bool usb_device_diag_periodic_cdc_suppressed(void);
void usb_device_diag_set_stage(const char *stage);
const char *usb_device_diag_get_stage(void);

#ifdef __cplusplus
}
#endif
