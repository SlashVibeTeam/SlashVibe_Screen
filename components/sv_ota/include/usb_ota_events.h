#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    USB_OTA_EVENT_BEGIN = 0,
    USB_OTA_EVENT_FLASH_BEGIN,
    USB_OTA_EVENT_PROGRESS,
    USB_OTA_EVENT_VERIFYING,
    USB_OTA_EVENT_DONE,
    USB_OTA_EVENT_ABORT,
} usb_ota_event_type_t;

typedef struct {
    usb_ota_event_type_t type;
    size_t expected_size;
    size_t written;
    const char *partition;
    /* True only while a newly registered observer receives the retained
     * snapshot. */
    bool replay;
} usb_ota_event_t;

/*
 * Returning false rejects BEGIN or VERIFYING admission. The runtime sends the
 * same observer a local ABORT terminal event. A live observer remains installed
 * for the next attempt; a newly registered observer that rejects snapshot replay
 * is unregistered. Return true for informational FLASH_BEGIN, PROGRESS, DONE,
 * and ABORT events. The callback runs inside the runtime's event transaction and
 * must not re-enter usb_ota_session_runtime_* APIs.
 */
typedef bool (*usb_ota_event_cb_t)(const usb_ota_event_t *event, void *user);

#ifdef __cplusplus
}
#endif
