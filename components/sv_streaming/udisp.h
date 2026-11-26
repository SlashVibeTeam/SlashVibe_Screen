#pragma once

#include <stddef.h>
#include <stdint.h>

enum {
    SV_UDISP_HEADER_SIZE = 16,
    SV_UDISP_JPEG = 3,
    SV_UDISP_WIDTH = 480,
    SV_UDISP_HEIGHT = 800,
    SV_UDISP_MAX_JPEG = 320 * 1024,
};

/* Zero means this packet starts no supported frame. */
size_t sv_udisp_jpeg_size(const uint8_t *packet, size_t size);
