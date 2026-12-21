#pragma once

#include "slashvibe_hostlink.h"
#include "slashvibe_hostlink_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* host-platform-v1: opcode 0x2B, version 1, platform, two reserved zero bytes.
 * Returns true and writes *out only for a well-formed macOS or Windows frame;
 * any other frame is ignored and *out is left unchanged. */
static inline bool slashvibe_host_platform_frame_parse(const uint8_t *frame, size_t size,
                                                       slashvibe_host_platform_t *out)
{
    if(size != 5 || frame[0] != SLASHVIBE_HOSTLINK_OPCODE_HOST_PLATFORM ||
       frame[1] != 1 || frame[3] || frame[4]) return false;
    if(frame[2] != SLASHVIBE_HOST_PLATFORM_MACOS &&
       frame[2] != SLASHVIBE_HOST_PLATFORM_WINDOWS) return false;
    *out = (slashvibe_host_platform_t)frame[2];
    return true;
}
