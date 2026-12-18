#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sv_ctl1_stream.h"
#include "bsp/mic_tx_usb.h"

#define SV_CTL1_TX_DOCK_EVENT "status.dock.changed"
#define SV_CTL1_TX_DOCK_READ "status.dock.read"

/* {"docked":true|false|null,"at_ms":<P4 ms of the last change>} */
const char *sv_ctl1_tx_dock_json(const slashvibe_tx_usb_dock_t *dock, char *out, size_t size);
const char *sv_ctl1_tx_dock(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);

/* Last sent value, scoped to one CDC binding: the first ready poll sends the
 * current value unconditionally, later polls only on change. */
typedef struct {
    bool attempted, sent;
    uint32_t last_poll_ms;
    slashvibe_tx_usb_dock_t last;
} sv_ctl1_dock_events_t;
void sv_ctl1_poll_tx_dock(sv_ctl1_dock_events_t *events, sv_ctl1_stream_t *stream,
                          const slashvibe_tx_usb_dock_t *now);
