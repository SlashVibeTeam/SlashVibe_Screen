#include "hostlink/bridge_reply.h"
#include "hostlink/maintenance_frame.h"
#include "hostlink/usb_frame_tx.h"
#include "slashvibe_hostlink_protocol.h"
#include "esp_log.h"

sv_bridge_origin_t sv_bridge_origin(const usb_ota_bin_frame_t *frame, uint32_t generation)
{
    return (sv_bridge_origin_t){.generation=generation,
        .seq=frame->seq, .type=frame->type, .length=frame->payload_len};
}

bool sv_bridge_current(const sv_bridge_origin_t *origin)
{
    return origin->generation == usb_cdc_runtime_connection_generation();
}

static void send_result(const sv_bridge_origin_t *origin, const uint8_t *body, size_t size)
{
    esp_err_t result = size ? sv_usb_frame_write(SV_USB_MAINTENANCE, body, size, origin->generation, 250)
                            : ESP_ERR_INVALID_SIZE;
    if(result != ESP_OK && sv_bridge_current(origin))
        ESP_LOGW("usb_bridge", "reply failed seq=%u err=%d", origin->seq, result);
}

void sv_bridge_ack(const sv_bridge_origin_t *origin, uint32_t offset)
{
    usb_ota_bin_frame_t request = {.type=origin->type, .seq=origin->seq};
    uint8_t body[10];
    size_t length = sv_maintenance_ack(body, &request, offset, origin->length);
    send_result(origin, body, length);
}

void sv_bridge_error(const sv_bridge_origin_t *origin, esp_err_t code, const char *detail)
{
    usb_ota_bin_frame_t request = {.type=origin->type, .seq=origin->seq};
    uint8_t body[192];
    size_t length = sv_maintenance_error(body, sizeof(body), &request, code, detail);
    send_result(origin, body, length);
}

void sv_bridge_status(const sv_bridge_origin_t *origin, uint8_t state, uint8_t detail,
                      uint32_t offset, uint16_t max_chunk, uint32_t revision)
{
    uint8_t body[16] = {0x84, origin->type};
    slashvibe_hostlink_write_le16(body+2, origin->seq);
    body[4] = state;
    body[5] = detail;
    slashvibe_hostlink_write_le32(body+6, offset);
    slashvibe_hostlink_write_le16(body+10, max_chunk);
    slashvibe_hostlink_write_le32(body+12, revision);
    send_result(origin, body, sizeof(body));
}
