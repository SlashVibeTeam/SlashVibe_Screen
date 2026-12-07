#pragma once

#include "hostlink/maintenance_request.h"

/* HDLC address 5; caller retains the frame until consumption is complete. */
bool sv_maintenance_decode(const uint8_t *body, size_t size, usb_ota_bin_frame_t *out);
size_t sv_maintenance_ack(uint8_t out[10], const usb_ota_bin_frame_t *request,
                          uint32_t argument, uint16_t accepted);
size_t sv_maintenance_error(uint8_t *out, size_t capacity, const usb_ota_bin_frame_t *request,
                            esp_err_t error, const char *reason);
size_t sv_maintenance_done(uint8_t *out, size_t capacity, const usb_ota_bin_frame_t *request,
                           uint32_t written, const char *partition);
size_t sv_maintenance_status(uint8_t *out, size_t capacity, const usb_ota_bin_frame_t *request,
                             bool active, bool finished, uint32_t written, uint32_t expected,
                             const char *partition);

void sv_maintenance_header(uint8_t *out, uint8_t kind, const usb_ota_bin_frame_t *request);
size_t sv_maintenance_capabilities(uint8_t *out, size_t capacity, const usb_ota_bin_frame_t *request,
                                   uint16_t flags, const uint8_t *layout_digest, const char *profile,
                                   uint32_t app_capacity);
