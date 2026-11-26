#pragma once

#include <stdbool.h>

#include "hostlink/maintenance_request.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_tx_usb_ota_bridge_init(void);
void slashvibe_tx_usb_ota_bridge_poll(void);
void slashvibe_tx_usb_ota_bridge_disconnect(void);
bool slashvibe_tx_usb_ota_bridge_is_active(void);
bool slashvibe_tx_usb_ota_bridge_process(const usb_ota_bin_frame_t *frame, uint32_t generation);

#ifdef __cplusplus
}
#endif
