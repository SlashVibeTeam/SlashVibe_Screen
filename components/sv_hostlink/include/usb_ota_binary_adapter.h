#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void usb_ota_binary_adapter_receive(const uint8_t *body, size_t size);
void usb_ota_binary_adapter_timeout(void);
void usb_ota_binary_adapter_reset(void);
void usb_ota_binary_adapter_set_early_maintenance_only(bool early_maintenance_only);
bool usb_ota_binary_adapter_try_enable_hostlink(void);

#ifdef __cplusplus
}
#endif
