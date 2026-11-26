#pragma once

#include "slashvibe_beep_command.h"
#include "slashvibe_boot_command.h"
#include "slashvibe_device_command.h"
#include "slashvibe_help_command.h"
#include "slashvibe_hostlink_command.h"
#include "slashvibe_restart_command.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const slashvibe_hostlink_command_io_t usb_debug_basic_hostlink_io;
extern const slashvibe_hostlink_command_ops_t usb_debug_basic_hostlink_ops;
extern const slashvibe_device_command_io_t usb_debug_basic_device_io;
extern const slashvibe_device_command_ops_t usb_debug_basic_device_ops;
extern const slashvibe_boot_command_io_t usb_debug_basic_boot_io;
extern const slashvibe_boot_command_ops_t usb_debug_basic_boot_ops;
extern const slashvibe_beep_command_io_t usb_debug_basic_beep_io;
extern const slashvibe_beep_command_ops_t usb_debug_basic_beep_ops;
extern const slashvibe_help_command_io_t usb_debug_basic_help_io;
extern const slashvibe_restart_command_io_t usb_debug_basic_restart_io;
extern const slashvibe_restart_command_ops_t usb_debug_basic_restart_ops;

#ifdef __cplusplus
}
#endif
