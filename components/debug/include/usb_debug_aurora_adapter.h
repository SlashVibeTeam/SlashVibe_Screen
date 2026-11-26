#pragma once

#ifndef SLASHVIBE_AURORA_TEST
#define SLASHVIBE_AURORA_TEST 0
#endif

#include "slashvibe_aurora_command.h"

#ifdef __cplusplus
extern "C" {
#endif

#if SLASHVIBE_AURORA_TEST
typedef struct { void (*emit)(const char *line, void *context); void *context; } usb_debug_aurora_reply_t;
extern const slashvibe_aurora_command_io_t usb_debug_aurora_adapter_io;
extern const slashvibe_aurora_command_ops_t usb_debug_aurora_adapter_ops;
#endif

#ifdef __cplusplus
}
#endif
