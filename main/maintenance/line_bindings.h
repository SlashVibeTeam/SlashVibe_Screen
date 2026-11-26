#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool usb_debug_command_runtime_process_line(const char *line);

#ifdef __cplusplus
}
#endif
