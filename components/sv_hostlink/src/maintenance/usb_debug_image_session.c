#include "usb_debug_image_session.h"

#include <string.h>

bool usb_debug_image_session_begin(usb_debug_image_session_t *session,
                                   size_t byte_count,
                                   uint32_t expected_crc)
{
    if(session == NULL || byte_count != USB_DEBUG_IMAGE_BYTE_COUNT) return false;
    *session = (usb_debug_image_session_t) {
        .active = true,
        .written = 0,
        .expected_crc = expected_crc,
    };
    return true;
}

bool usb_debug_image_session_accept(usb_debug_image_session_t *session,
                                    size_t offset,
                                    size_t length)
{
    if(session == NULL || !session->active || length == 0 ||
       offset != session->written || length > USB_DEBUG_IMAGE_BYTE_COUNT - session->written) {
        return false;
    }
    session->written += length;
    return true;
}

bool usb_debug_image_session_can_commit(const usb_debug_image_session_t *session)
{
    return session != NULL && session->active && session->written == USB_DEBUG_IMAGE_BYTE_COUNT;
}

void usb_debug_image_session_reset(usb_debug_image_session_t *session)
{
    if(session != NULL) memset(session, 0, sizeof(*session));
}
