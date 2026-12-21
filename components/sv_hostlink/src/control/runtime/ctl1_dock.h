#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sv_ctl1_stream.h"
#include "bsp/mic_tx_usb.h"

#define SV_CTL1_TX_DOCK_EVENT "status.dock.changed"
#define SV_CTL1_TX_DOCK_READ "status.dock.read"
/* After any OTA ends, keep events paused this long: TX reboots after its
 * own update and only then drops off USB. */
#define SV_CTL1_TX_DOCK_OTA_TAIL_MS 10000U

/* {"docked":true|false|null,"at_ms":<P4 ms of the last change>} */
const char *sv_ctl1_tx_dock_json(const slashvibe_tx_usb_dock_t *dock, char *out, size_t size);
const char *sv_ctl1_tx_dock(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);

/* Last sent value, scoped to one CDC binding: the first ready poll sends the
 * current value unconditionally, later polls only on change. */
typedef struct {
    bool attempted, sent, ota_seen;
    uint32_t last_poll_ms, ota_seen_ms;
    slashvibe_tx_usb_dock_t last;
} sv_ctl1_dock_events_t;
/* Records OTA activity and returns whether dock events are paused: true while
 * a Screen or TX OTA runs and for the tail after it. */
bool sv_ctl1_update_tx_dock_pause(sv_ctl1_dock_events_t *events, bool ota_active,
                                  uint32_t now_ms);
void sv_ctl1_poll_tx_dock(sv_ctl1_dock_events_t *events, sv_ctl1_stream_t *stream,
                          const slashvibe_tx_usb_dock_t *dock);
