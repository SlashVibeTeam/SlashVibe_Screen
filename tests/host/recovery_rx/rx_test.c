#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bsp/usb_device.h"
#include "hostlink/usb_frame_tx.h"
#include "recovery_ctl1.h"
#include "recovery_display.h"
#include "recovery_protocol.h"
#include "recovery_usb.h"
#include "usb_ota_session_runtime.h"

static bsp_usb_cdc_rx_callbacks_t rx;
static bool in_critical, in_usb, ota_active;
static unsigned aborts, resets, warnings;
static unsigned fifo_seed;
static size_t fifo_head, fifo_left;
static uint8_t delivered[16384];
static size_t delivered_count;
static bool disconnect_after_first, disconnect_while_resetting;

void recovery_test_enter(portMUX_TYPE *mux)
{
    assert(*mux == 0 && !in_critical);
    ++*mux;
    in_critical = true;
}

void recovery_test_leave(portMUX_TYPE *mux)
{
    assert(*mux == 1 && in_critical);
    --*mux;
    in_critical = false;
}

void recovery_test_log(const char *tag, const char *format, ...)
{
    (void)tag;
    (void)format;
    assert(!in_critical);
    ++warnings;
}

esp_err_t bsp_usb_device_prepare(void) { return ESP_OK; }
esp_err_t bsp_usb_device_start(bsp_usb_device_event_cb_t event, void *ctx)
{
    assert(event == NULL && ctx == NULL);
    return ESP_OK;
}
esp_err_t bsp_usb_cdc_rx_bind(const bsp_usb_cdc_rx_callbacks_t *callbacks)
{
    rx = *callbacks;
    return ESP_OK;
}
uint32_t bsp_usb_cdc_rx_available(void) { assert(in_usb && !in_critical); return fifo_left; }
uint32_t bsp_usb_cdc_rx_read(void *dst, uint32_t capacity)
{
    assert(in_usb && !in_critical && capacity <= 512U);
    size_t n = fifo_left < capacity ? fifo_left : capacity;
    for(size_t i = 0; i < n; ++i) ((uint8_t *)dst)[i] = (uint8_t)(fifo_seed + fifo_head + i);
    fifo_head += n;
    fifo_left -= n;
    return n;
}

static void receive_event(void)
{
    in_usb = true;
    rx.received(0);
    in_usb = false;
}

static void packet(unsigned seed, size_t length)
{
    assert(fifo_left == 0);
    fifo_seed = seed;
    fifo_head = 0;
    fifo_left = length;
    receive_event();
}

static void invalidate(void)
{
    assert(!in_critical);
    uint32_t previous = slashvibe_recovery_usb_generation();
    in_usb = true;
    rx.reset();
    in_usb = false;
    assert(slashvibe_recovery_usb_generation() == previous + 1);
}

void sv_usb_hdlc_reset(void) { assert(!in_critical && !in_usb); ++resets; }

void sv_usb_hdlc_receive(const uint8_t *data, size_t size, sv_usb_frame_fn dispatch, void *ctx)
{
    /* A frame callback is triggered every byte, ensuring that the break connection is inserted between two frames within the same popped block. */
    assert(!in_critical && !in_usb && size <= 512U);
    for(size_t i = 0; i < size; ++i) {
        dispatch(SV_USB_CONTROL_MESSAGE, data + i, 1, ctx);
        if(disconnect_after_first) {
            disconnect_after_first = false;
            invalidate();
            packet(211, 2);
        }
    }
}

void recovery_ctl1_receive(const uint8_t *data, size_t size)
{
    assert(!in_critical && !in_usb && size == 1 && delivered_count < sizeof(delivered));
    delivered[delivered_count++] = *data;
}
void recovery_ctl1_reset(void)
{
    assert(!in_critical && !in_usb);
    if(disconnect_while_resetting) {
        disconnect_while_resetting = false;
        invalidate();
        packet(191, 3);
    }
}
void recovery_ctl1_poll(void) {}
TickType_t xTaskGetTickCount(void) { return 0; }
void esp_restart(void) { abort(); }

bool usb_ota_session_runtime_is_active(void) { return ota_active; }
void usb_ota_session_runtime_abort_with_event(void) { assert(ota_active); ota_active = false; ++aborts; }
bool usb_ota_session_runtime_abort_if_timed_out(void) { return false; }
bool usb_ota_session_runtime_begin(size_t n, const uint8_t *sha, size_t size)
{ (void)n; (void)sha; (void)size; abort(); }
bool usb_ota_session_runtime_write_chunk(size_t o, const uint8_t *data, size_t n)
{ (void)o; (void)data; (void)n; abort(); }
bool usb_ota_session_runtime_finish(void) { abort(); }
void usb_ota_session_runtime_get_status(usb_ota_session_runtime_status_t *s) { (void)s; abort(); }
void usb_ota_session_runtime_report_boot_state(void) {}
void slashvibe_recovery_display_show_test(void) { abort(); }
void slashvibe_recovery_display_set_usb_ready(void) { abort(); }
void slashvibe_recovery_display_format_status(char *b, size_t n) { (void)b; (void)n; abort(); }
esp_err_t sv_usb_frame_write_bound(uint8_t address, const void *body, size_t n, uint32_t gen,
                                   uint32_t timeout, uint32_t (*live)(void))
{ (void)address; (void)body; (void)n; (void)gen; (void)timeout; (void)live; abort(); }

static void expect_bytes(unsigned seed, size_t length)
{
    assert(delivered_count == length);
    for(size_t i = 0; i < length; ++i) assert(delivered[i] == (uint8_t)(seed + i));
    delivered_count = 0;
}

static void test_budgets_and_wrap(void)
{
    packet(0, 6000);
    assert(fifo_left == 6000 - 4096);
    receive_event();
    slashvibe_recovery_usb_poll();
    expect_bytes(0, 4096);
    packet(6000, 4000); /* The loop tail crosses boundaries, and there are still 1904 bytes from the previous batch. */
    slashvibe_recovery_usb_poll();
    expect_bytes(4096, 4096);
    slashvibe_recovery_usb_poll();
    expect_bytes(8192, 10000 - 8192);
}

static void test_reconnect(void)
{
    packet(51, 33);
    ota_active = true;
    invalidate();
    packet(99, 8);
    slashvibe_recovery_usb_poll();
    expect_bytes(99, 8);
    assert(aborts == 1 && !ota_active);

    packet(17, 8);
    disconnect_after_first = true;
    slashvibe_recovery_usb_poll();
    assert(delivered_count == 3 && delivered[0] == 17 && delivered[1] == 211 && delivered[2] == 212);
    delivered_count = 0;

    invalidate();
    packet(70, 8);
    disconnect_while_resetting = true;
    slashvibe_recovery_usb_poll();
    expect_bytes(191, 3);
}

static void test_overflow(void)
{
    unsigned initial = slashvibe_recovery_usb_generation();
    packet(0, 4096);
    packet(3, 3996);
    packet(9, 1024); /* Only 100 spaces are available; it is not allowed to publish half a 512-byte block in the next generation. */
    assert(fifo_left == 0 && warnings == 1);
    assert(slashvibe_recovery_usb_generation() == initial + 1);
    packet(121, 27);
    slashvibe_recovery_usb_poll();
    expect_bytes(121, 27);
}

int main(void)
{
    slashvibe_recovery_protocol_init();
    assert(slashvibe_recovery_usb_start() == ESP_OK && rx.received && rx.reset);
    test_budgets_and_wrap();
    test_reconnect();
    test_overflow();
    assert(resets == 6);  /* Initially, there was one connection boundary, followed by four overflows. */
    puts("Recovery RX generation, budget, wrap and overflow checks passed");
}
