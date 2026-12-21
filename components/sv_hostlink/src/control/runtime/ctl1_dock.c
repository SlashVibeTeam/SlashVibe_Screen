#include "ctl1_dock.h"

#include <inttypes.h>
#include <stdio.h>

#define DOCK_POLL_MS 100U

const char *sv_ctl1_tx_dock_json(const slashvibe_tx_usb_dock_t *dock, char *out, size_t size)
{
    const char *docked = dock->state == SLASHVIBE_TX_USB_DOCK_DOCKED ? "true" :
                         dock->state == SLASHVIBE_TX_USB_DOCK_UNDOCKED ? "false" : "null";
    int n = snprintf(out, size, "{\"docked\":%s,\"at_ms\":%" PRIu32 "}", docked, dock->changed_ms);
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

const char *sv_ctl1_tx_dock(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out,
                            size_t size)
{
    (void)device;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    slashvibe_tx_usb_dock_t dock;
    slashvibe_tx_usb_runtime_get_dock(&dock);
    return sv_ctl1_tx_dock_json(&dock, out, size);
}

bool sv_ctl1_update_tx_dock_pause(sv_ctl1_dock_events_t *events, bool ota_active,
                                  uint32_t now_ms)
{
    if(ota_active) {
        events->ota_seen = true;
        events->ota_seen_ms = now_ms;
        return true;
    }
    if(!events->ota_seen) return false;
    if(now_ms - events->ota_seen_ms < SV_CTL1_TX_DOCK_OTA_TAIL_MS) return true;
    events->ota_seen = false;
    return false;
}

void sv_ctl1_poll_tx_dock(sv_ctl1_dock_events_t *events, sv_ctl1_stream_t *stream,
                          const slashvibe_tx_usb_dock_t *dock)
{
    if(!stream->session.ready || stream->count || stream->session.worker ||
       stream->quarantined) return;
    const uint32_t now = stream->transport->now_ms();
    if(events->attempted && now - events->last_poll_ms < DOCK_POLL_MS) return;
    events->attempted = true;
    events->last_poll_ms = now;
    if(events->sent && events->last.state == dock->state) return;
    char body[48];
    if(sv_ctl1_tx_dock_json(dock, body, sizeof(body)) != NULL) return;
    if(sv_ctl1_stream_try_event(stream, "TX", SV_CTL1_TX_DOCK_EVENT, body)) {
        events->sent = true;
        events->last = *dock;
    }
}
