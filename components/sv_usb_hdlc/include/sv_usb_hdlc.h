#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SV_USB_DEVICE = 1,
    SV_USB_CONTROL_MESSAGE = 2,
    SV_USB_AUDIO = 3,
    SV_USB_DEBUG = 4,
    SV_USB_MAINTENANCE = 5,
    SV_USB_PAYLOAD_MAX = 2304,
    /* Two flags and worst-case escaping of address, control, payload and FCS. */
    SV_USB_ENCODED_MAX = 2 + 2 * (1 + 1 + SV_USB_PAYLOAD_MAX + 4),
};

/* Only the CDC reader calls receive/reset. Payload is valid during the callback. */
typedef void (*sv_usb_frame_fn)(uint8_t address, const uint8_t *data, size_t size, void *ctx);
void sv_usb_hdlc_reset(void);
void sv_usb_hdlc_receive(const uint8_t *data, size_t size, sv_usb_frame_fn dispatch, void *ctx);

/* Encode into caller-owned storage before handing the frame to the serial writer.
 * A zero return means the buffer contains no frame suitable for transmission. */
size_t sv_usb_hdlc_encode(uint8_t address, const void *data, size_t size,
                          uint8_t *output, size_t capacity);

#ifdef __cplusplus
}
#endif
