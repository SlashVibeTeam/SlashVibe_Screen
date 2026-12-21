#include "hostlink/ctl1_dock.h"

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

const char *sv_ctl1_tx_dock(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)device;
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    slashvibe_tx_usb_dock_t dock;
    slashvibe_tx_usb_runtime_get_dock(&dock);
    return sv_ctl1_tx_dock_json(&dock, out, size);
}

bool sv_ctl1_dock_paused(sv_ctl1_dock_events_t *e, bool ota_active, uint32_t now)
{
    if(ota_active) {
        e->ota_seen = true;
        e->ota_seen_ms = now;
        return true;
    }
    if(!e->ota_seen) return false;
    if(now - e->ota_seen_ms < SV_CTL1_TX_DOCK_OTA_TAIL_MS) return true;
    e->ota_seen = false;
    return false;
}

void sv_ctl1_poll_tx_dock(sv_ctl1_dock_events_t *e, sv_ctl1_stream_t *s, const slashvibe_tx_usb_dock_t *now_dock)
{
    if(!s->session.ready || s->count || s->session.worker || s->quarantined) return;
    const uint32_t now = s->transport->now_ms();
    if(e->attempted && now - e->last_poll_ms < DOCK_POLL_MS) return;
    e->attempted = true;
    e->last_poll_ms = now;
    if(e->sent && e->last.state == now_dock->state) return;
    char body[48];
    if(sv_ctl1_tx_dock_json(now_dock, body, sizeof(body)) != NULL) return;
    if(sv_ctl1_stream_try_event(s, "TX", SV_CTL1_TX_DOCK_EVENT, body)) {
        e->sent = true;
        e->last = *now_dock;
    }
}
