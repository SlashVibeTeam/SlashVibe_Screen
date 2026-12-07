#include "hostlink/maintenance_frame.h"
#include "slashvibe_hostlink_protocol.h"
#include <string.h>

bool sv_maintenance_decode(const uint8_t *body, size_t size, usb_ota_bin_frame_t *out)
{
    if(!out || !body || size < 7 || size - 7 > USB_OTA_BIN_PROTOCOL_PAYLOAD_MAX) return false;
    *out = (usb_ota_bin_frame_t){
        .type = body[0], .seq = slashvibe_hostlink_read_le16(body + 1),
        .arg0 = slashvibe_hostlink_read_le32(body + 3),
        .payload = body + 7, .payload_len = (uint16_t)(size - 7),
    };
    return out->seq != 0;
}

void sv_maintenance_header(uint8_t *out, uint8_t kind, const usb_ota_bin_frame_t *request)
{
    out[0] = kind;
    out[1] = request->type;
    slashvibe_hostlink_write_le16(out + 2, request->seq);
}

size_t sv_maintenance_ack(uint8_t out[10], const usb_ota_bin_frame_t *request,
                          uint32_t argument, uint16_t accepted)
{
    sv_maintenance_header(out, 0x80, request);
    slashvibe_hostlink_write_le32(out + 4, argument);
    slashvibe_hostlink_write_le16(out + 8, accepted);
    return 10;
}

static size_t append_text(uint8_t *out, size_t capacity, size_t offset, const char *text)
{
    size_t size = text ? strlen(text) : 0;
    if(size > capacity - offset) return 0;
    if(size) memcpy(out + offset, text, size);
    return offset + size;
}

size_t sv_maintenance_error(uint8_t *out, size_t capacity, const usb_ota_bin_frame_t *request,
                            esp_err_t error, const char *reason)
{
    if(capacity < 8) return 0;
    sv_maintenance_header(out, 0x81, request);
    slashvibe_hostlink_write_le32(out + 4, (uint32_t)error);
    return append_text(out, capacity, 8, reason);
}

size_t sv_maintenance_done(uint8_t *out, size_t capacity, const usb_ota_bin_frame_t *request,
                           uint32_t written, const char *partition)
{
    if(capacity < 8 || !partition || !*partition) return 0;
    sv_maintenance_header(out, 0x83, request);
    slashvibe_hostlink_write_le32(out + 4, written);
    return append_text(out, capacity, 8, partition);
}

size_t sv_maintenance_status(uint8_t *out, size_t capacity, const usb_ota_bin_frame_t *request,
                             bool active, bool finished, uint32_t written, uint32_t expected,
                             const char *partition)
{
    if(capacity < 14) return 0;
    sv_maintenance_header(out, 0x82, request);
    out[4] = active;
    out[5] = finished;
    slashvibe_hostlink_write_le32(out + 6, written);
    slashvibe_hostlink_write_le32(out + 10, expected);
    return append_text(out, capacity, 14, partition);
}

size_t sv_maintenance_capabilities(uint8_t *out, size_t capacity, const usb_ota_bin_frame_t *request,
                                   uint16_t flags, const uint8_t *layout_digest, const char *profile,
                                   uint32_t app_capacity)
{
    if(capacity < 8) return 0;
    sv_maintenance_header(out, 0x85, request);
    slashvibe_hostlink_write_le16(out + 4, USB_OTA_BIN_PROTOCOL_PAYLOAD_MAX);
    slashvibe_hostlink_write_le16(out + 6, flags);
    if(!(flags & USB_OTA_BIN_CAPABILITY_LAYOUT)) return 8;
    if(capacity < 44 || !app_capacity || !layout_digest || !profile || !*profile) return 0;
    slashvibe_hostlink_write_le32(out + 8, app_capacity);
    memcpy(out + 12, layout_digest, 32);
    return append_text(out, capacity, 44, profile);
}
