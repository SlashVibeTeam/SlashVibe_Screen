#pragma once
#include <stdbool.h>
#include "hostlink/maintenance_request.h"

/* Local SVBIN maintenance extension; not an SVF1 route/type allocation. */
bool slashvibe_rx_uart_ota_bridge_process(const usb_ota_bin_frame_t *frame, uint32_t generation);
/* CDC owner only; an unconfirmed END keeps the lease across UART faults. */
bool slashvibe_rx_uart_ota_bridge_is_active(void);
void slashvibe_rx_uart_ota_bridge_disconnect(void);
