#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    USB_DEBUG_IMAGE_WIDTH = 800,
    USB_DEBUG_IMAGE_HEIGHT = 480,
    USB_DEBUG_IMAGE_BYTES_PER_PIXEL = 2,
    USB_DEBUG_IMAGE_BYTE_COUNT = USB_DEBUG_IMAGE_WIDTH * USB_DEBUG_IMAGE_HEIGHT *
                                 USB_DEBUG_IMAGE_BYTES_PER_PIXEL,
};

typedef struct {
    bool active;
    size_t written;
    uint32_t expected_crc;
} usb_debug_image_session_t;

bool usb_debug_image_session_begin(usb_debug_image_session_t *session,
                                   size_t byte_count,
                                   uint32_t expected_crc);
bool usb_debug_image_session_accept(usb_debug_image_session_t *session,
                                    size_t offset,
                                    size_t length);
bool usb_debug_image_session_can_commit(const usb_debug_image_session_t *session);
void usb_debug_image_session_reset(usb_debug_image_session_t *session);

#ifdef __cplusplus
}
#endif
