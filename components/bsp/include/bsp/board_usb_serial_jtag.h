#pragma once

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

/* The GPIO24/25 of V6 has been allocated to POGO FAULT/EN, and cannot be used for USJ PHY.
 * Special high-speed USB, CDC, and GPIO26/27 FS Host are not subject to this restriction. */
#if CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL || CONFIG_SLASHVIBE_RECOVERY_BOARD_REAL_V6
#if CONFIG_USJ_ENABLE_USB_SERIAL_JTAG || CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED
#error "V6 GPIO24/25 belong to POGO; disable USB Serial/JTAG PHY and console"
#endif
#if CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL && CONFIG_SLASHVIBE_POGO_POWER_ENABLE
/* The Kconfig default values will not override the old sdkconfig; the native idf.py/IDE must also reject the old mappings. */
#if CONFIG_SLASHVIBE_POGO_EN_GPIO != 25 || CONFIG_SLASHVIBE_POGO_FAULT_GPIO != 24
#error "V6 POGO requires EN=25 and FAULT=24; regenerate the board sdkconfig"
#endif
#endif
#endif
