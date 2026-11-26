#include "udisp.h"

static unsigned read_le16(const uint8_t *data)
{
    return data[0] | ((unsigned)data[1] << 8);
}

size_t sv_udisp_jpeg_size(const uint8_t *packet, size_t size)
{
    if(size < SV_UDISP_HEADER_SIZE || packet[2] != SV_UDISP_JPEG ||
       read_le16(packet + 4) != 0 || read_le16(packet + 6) != 0 ||
       read_le16(packet + 8) != SV_UDISP_WIDTH || read_le16(packet + 10) != SV_UDISP_HEIGHT) {
        return 0;
    }
    const uint32_t length = ((uint32_t)read_le16(packet + 12) |
                             ((uint32_t)read_le16(packet + 14) << 16)) >> 10;
    return length <= SV_UDISP_MAX_JPEG ? length : 0;
}
