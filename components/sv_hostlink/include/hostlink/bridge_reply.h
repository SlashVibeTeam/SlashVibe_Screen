#pragma once
#include "hostlink/maintenance_request.h"

/* Copied before handing a request to a downstream device. No borrowed data. */
typedef struct {
    uint32_t generation;
    uint16_t seq, length;
    uint8_t type;
} sv_bridge_origin_t;

sv_bridge_origin_t sv_bridge_origin(const usb_ota_bin_frame_t *frame, uint32_t generation);
bool sv_bridge_current(const sv_bridge_origin_t *origin);
void sv_bridge_ack(const sv_bridge_origin_t *origin, uint32_t offset);
void sv_bridge_error(const sv_bridge_origin_t *origin, esp_err_t code, const char *detail);
void sv_bridge_status(const sv_bridge_origin_t *origin, uint8_t state, uint8_t detail,
                      uint32_t offset, uint16_t max_chunk, uint32_t revision);
