#pragma once

#include "slashvibe_blend_command.h"
#include "slashvibe_fade_command.h"
#include "slashvibe_psram_command.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const slashvibe_fade_command_io_t usb_debug_perf_fade_io;
extern const slashvibe_fade_command_ops_t usb_debug_perf_fade_ops;
extern const slashvibe_blend_command_io_t usb_debug_perf_blend_io;
extern const slashvibe_blend_command_ops_t usb_debug_perf_blend_ops;
extern const slashvibe_psram_command_io_t usb_debug_perf_psram_io;
extern const slashvibe_psram_command_ops_t usb_debug_perf_psram_ops;

#ifdef __cplusplus
}
#endif
