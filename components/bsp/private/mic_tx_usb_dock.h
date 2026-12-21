#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "bsp/mic_tx_usb.h"

/* A TX that just got VBUS needs time to enumerate; until then an empty bus
 * says nothing about the dock. */
#define SLASHVIBE_TX_USB_DOCK_ENUM_GRACE_MS 1500u

typedef struct {
    slashvibe_tx_usb_dock_t dock;
    bool power_ready;
    uint32_t ready_since_ms;
} slashvibe_tx_usb_dock_tracker_t;

/* Pure step, called by the USB worker each pass. Returns true on change. */
static inline bool slashvibe_tx_usb_dock_update(slashvibe_tx_usb_dock_tracker_t *t,
                                                bool power_ready, bool device_present,
                                                uint32_t now_ms)
{
    slashvibe_tx_usb_dock_state_t next;
    if (!power_ready) {
        t->power_ready = false;
        next = SLASHVIBE_TX_USB_DOCK_UNKNOWN;
    } else {
        if (!t->power_ready) {
            t->power_ready = true;
            t->ready_since_ms = now_ms;
        }
        if (device_present) {
            next = SLASHVIBE_TX_USB_DOCK_DOCKED;
        } else if (t->dock.state == SLASHVIBE_TX_USB_DOCK_UNKNOWN &&
                   now_ms - t->ready_since_ms < SLASHVIBE_TX_USB_DOCK_ENUM_GRACE_MS) {
            next = SLASHVIBE_TX_USB_DOCK_UNKNOWN;
        } else {
            next = SLASHVIBE_TX_USB_DOCK_UNDOCKED;
        }
    }
    if (next == t->dock.state) {
        return false;
    }
    t->dock.state = next;
    t->dock.changed_ms = now_ms;
    return true;
}
