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
/* Nonblocking CDC check for dock events only. A read-only QUERY does not
 * imply a transfer. Always use is_active() for maintenance exclusion. */
bool slashvibe_tx_usb_ota_bridge_has_recent_activity(void);
bool slashvibe_tx_usb_ota_bridge_process(const usb_ota_bin_frame_t *frame, uint32_t generation);

#ifdef __cplusplus
}
#endif
