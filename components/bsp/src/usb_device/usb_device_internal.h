#pragma once
#include <stdbool.h>
bool bsp_usb_cdc_rx_bound(void);
bool bsp_usb_cdc_rx_handles_reset(void);
void bsp_usb_cdc_rx_mounted(bool remounted);
void bsp_usb_cdc_rx_detached(void);
