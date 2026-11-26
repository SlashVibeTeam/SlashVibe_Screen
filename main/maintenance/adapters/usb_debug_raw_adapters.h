#pragma once

#include "slashvibe_display_raw_command.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const slashvibe_display_raw_command_io_t usb_debug_raw_display_io;
extern const slashvibe_display_raw_command_ops_t usb_debug_raw_main_ops;
extern const slashvibe_display_raw_command_ops_t usb_debug_raw_lcd_ops;

#ifdef __cplusplus
}
#endif
