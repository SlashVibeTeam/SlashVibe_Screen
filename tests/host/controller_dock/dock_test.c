/* Controller dock state: BSP tri-state tracker and the TX/status.dock.* wire. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ctl1_dock.h"
#include "mic_tx_usb_dock.h"

static slashvibe_tx_usb_dock_t s_runtime_dock;
void slashvibe_tx_usb_runtime_get_dock(slashvibe_tx_usb_dock_t *out) { *out = s_runtime_dock; }

static uint32_t s_now_ms;
static uint32_t s_generation = 7;
static sv_ctl1_tx_result_t s_next = SV_CTL1_TX_SENT;
static char s_wire[512];
static int s_frames;
static uint32_t now_ms(void) { return s_now_ms; }
static uint32_t generation(void) { return s_generation; }
static sv_ctl1_tx_result_t try_frame(const char *wire, size_t length, uint32_t gen)
{
    assert(gen == s_generation);
    if(s_next != SV_CTL1_TX_SENT) return s_next;
    memcpy(s_wire, wire, length);
    s_wire[length] = 0;
    ++s_frames;
    return SV_CTL1_TX_SENT;
}

static void tracker(void)
{
    slashvibe_tx_usb_dock_tracker_t t = {0};
    assert(t.dock.state == SLASHVIBE_TX_USB_DOCK_UNKNOWN);
    /* POGO off, faulted or cooling down: unknown, whatever the bus says. */
    assert(!slashvibe_tx_usb_dock_update(&t, false, true, 10));
    assert(t.dock.state == SLASHVIBE_TX_USB_DOCK_UNKNOWN);
    /* Power ready, bus empty: stay unknown through the enumeration grace. */
    assert(!slashvibe_tx_usb_dock_update(&t, true, false, 100));
    assert(!slashvibe_tx_usb_dock_update(&t, true, false,
                                         100 + SLASHVIBE_TX_USB_DOCK_ENUM_GRACE_MS - 1));
    assert(slashvibe_tx_usb_dock_update(&t, true, false,
                                        100 + SLASHVIBE_TX_USB_DOCK_ENUM_GRACE_MS));
    assert(t.dock.state == SLASHVIBE_TX_USB_DOCK_UNDOCKED);
    assert(t.dock.changed_ms == 100 + SLASHVIBE_TX_USB_DOCK_ENUM_GRACE_MS);
    /* Put on the dock: docked as soon as the TX enumerates. */
    assert(slashvibe_tx_usb_dock_update(&t, true, true, 5000));
    assert(t.dock.state == SLASHVIBE_TX_USB_DOCK_DOCKED && t.dock.changed_ms == 5000);
    assert(!slashvibe_tx_usb_dock_update(&t, true, true, 5100));
    assert(t.dock.changed_ms == 5000);
    /* Picked up: undocked at once, no grace once the state is known. */
    assert(slashvibe_tx_usb_dock_update(&t, true, false, 6000));
    assert(t.dock.state == SLASHVIBE_TX_USB_DOCK_UNDOCKED);
    /* Docked, then a POGO fault: unknown, never false. */
    assert(slashvibe_tx_usb_dock_update(&t, true, true, 7000));
    assert(slashvibe_tx_usb_dock_update(&t, false, true, 7100));
    assert(t.dock.state == SLASHVIBE_TX_USB_DOCK_UNKNOWN);
    /* Recovery restarts the grace: an empty bus right away is still unknown. */
    assert(!slashvibe_tx_usb_dock_update(&t, true, false, 10100));
    assert(slashvibe_tx_usb_dock_update(&t, true, true, 10900));
    assert(t.dock.state == SLASHVIBE_TX_USB_DOCK_DOCKED);
}

static void json(void)
{
    char out[64];
    slashvibe_tx_usb_dock_t d = {SLASHVIBE_TX_USB_DOCK_DOCKED, 123456};
    assert(!sv_ctl1_tx_dock_json(&d, out, sizeof(out)));
    assert(!strcmp(out, "{\"docked\":true,\"at_ms\":123456}"));
    d = (slashvibe_tx_usb_dock_t){SLASHVIBE_TX_USB_DOCK_UNDOCKED, 4294967295u};
    assert(!sv_ctl1_tx_dock_json(&d, out, sizeof(out)));
    assert(!strcmp(out, "{\"docked\":false,\"at_ms\":4294967295}"));
    d = (slashvibe_tx_usb_dock_t){SLASHVIBE_TX_USB_DOCK_UNKNOWN, 0};
    assert(!sv_ctl1_tx_dock_json(&d, out, sizeof(out)));
    assert(!strcmp(out, "{\"docked\":null,\"at_ms\":0}"));
    assert(!strcmp(sv_ctl1_tx_dock_json(&d, out, 10), "too_large"));

    sv_ctl1_value_t none = {"{}", 2}, extra = {"{\"x\":1}", 7};
    s_runtime_dock = (slashvibe_tx_usb_dock_t){SLASHVIBE_TX_USB_DOCK_DOCKED, 42};
    assert(!sv_ctl1_tx_dock(NULL, none, out, sizeof(out)));
    assert(!strcmp(out, "{\"docked\":true,\"at_ms\":42}"));
    assert(!strcmp(sv_ctl1_tx_dock(NULL, extra, out, sizeof(out)), "invalid_argument"));
}

static void events(void)
{
    static const sv_ctl1_transport_t transport = {generation, now_ms, try_frame};
    static sv_ctl1_stream_t s;
    sv_ctl1_device_t device = {.mode = "application", .board = "V6", .firmware = "test"};
    sv_ctl1_stream_reset(&s, &device, &transport);
    sv_ctl1_dock_events_t e = {0};
    slashvibe_tx_usb_dock_t d = {SLASHVIBE_TX_USB_DOCK_UNKNOWN, 0};

    /* Nothing before the host session is ready. */
    sv_ctl1_poll_tx_dock(&e, &s, &d);
    assert(s_frames == 0);
    s.session.ready = true;

    /* First ready poll sends the current value, even null. */
    s_now_ms = 1000;
    sv_ctl1_poll_tx_dock(&e, &s, &d);
    assert(s_frames == 1);
    assert(!strcmp(s_wire, "{\"id\":0,\"target\":\"TX\",\"method\":\"status.dock.changed\","
                           "\"seq\":1,\"event\":{\"docked\":null,\"at_ms\":0}}"));
    /* Unchanged: silent. */
    s_now_ms = 1200;
    sv_ctl1_poll_tx_dock(&e, &s, &d);
    assert(s_frames == 1);
    /* Change inside the 100 ms poll window waits for the next window. */
    d = (slashvibe_tx_usb_dock_t){SLASHVIBE_TX_USB_DOCK_DOCKED, 1250};
    s_now_ms = 1250;
    sv_ctl1_poll_tx_dock(&e, &s, &d);
    assert(s_frames == 1);
    s_now_ms = 1300;
    sv_ctl1_poll_tx_dock(&e, &s, &d);
    assert(s_frames == 2);
    assert(!strcmp(s_wire, "{\"id\":0,\"target\":\"TX\",\"method\":\"status.dock.changed\","
                           "\"seq\":2,\"event\":{\"docked\":true,\"at_ms\":1250}}"));
    /* Busy link: retried on a later poll, at_ms keeps the change time. */
    d = (slashvibe_tx_usb_dock_t){SLASHVIBE_TX_USB_DOCK_UNDOCKED, 2000};
    s_next = SV_CTL1_TX_BUSY;
    s_now_ms = 2000;
    sv_ctl1_poll_tx_dock(&e, &s, &d);
    assert(s_frames == 2);
    s_next = SV_CTL1_TX_SENT;
    s_now_ms = 2100;
    sv_ctl1_poll_tx_dock(&e, &s, &d);
    assert(s_frames == 3);
    assert(strstr(s_wire, "\"event\":{\"docked\":false,\"at_ms\":2000}"));
    /* A new binding resends the current value once. */
    e = (sv_ctl1_dock_events_t){0};
    s_now_ms = 2150;
    sv_ctl1_poll_tx_dock(&e, &s, &d);
    assert(s_frames == 4);
}

static void ota_pause(void)
{
    sv_ctl1_dock_events_t e = {0};
    assert(!sv_ctl1_update_tx_dock_pause(&e, false, 100));
    /* Screen or TX OTA running: paused. */
    assert(sv_ctl1_update_tx_dock_pause(&e, true, 1000));
    assert(sv_ctl1_update_tx_dock_pause(&e, true, 5000));
    /* TX reboots after the update ends: still paused through the tail. */
    assert(sv_ctl1_update_tx_dock_pause(&e, false, 5000 + SV_CTL1_TX_DOCK_OTA_TAIL_MS - 1));
    assert(!sv_ctl1_update_tx_dock_pause(&e, false, 5000 + SV_CTL1_TX_DOCK_OTA_TAIL_MS));
    assert(!sv_ctl1_update_tx_dock_pause(&e, false, 5000 + 2 * SV_CTL1_TX_DOCK_OTA_TAIL_MS));
    /* Wraparound of the u32 clock keeps the tail length. */
    e = (sv_ctl1_dock_events_t){0};
    assert(sv_ctl1_update_tx_dock_pause(&e, true, UINT32_MAX - 10));
    assert(sv_ctl1_update_tx_dock_pause(&e, false, 100));
    assert(!sv_ctl1_update_tx_dock_pause(&e, false, SV_CTL1_TX_DOCK_OTA_TAIL_MS));
}

int main(void)
{
    ota_pause();
    tracker();
    json();
    events();
    puts("controller_dock: ok");
    return 0;
}
