#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "bsp/usb_device.h"
#include "hostlink/ctl1_cdc.h"
#include "hostlink/maintenance_request.h"
#include "hostlink/usb_frame_tx.h"
#include "slashvibe_hostlink.h"
#include "sv_hostlink_maintenance.h"
#include "sv_usb_hdlc.h"
#include "usb_cdc_dispatcher.h"
#include "usb_cdc_runtime.h"
#include "usb_device_internal.h"
#include "usb_ota_binary_adapter.h"
#include "usb_ota_session_runtime.h"

static TaskFunction_t worker;
static jmp_buf yield_worker;
static unsigned waits_left;
static uint8_t fifo[1024];
static size_t fifo_size;
static bool reconnect_before_read;
static bool lock_contended;
static bool fifo_locked;
static char received[160];
static unsigned ota_begins;
static uint8_t maintenance_reply[160];
static size_t maintenance_reply_size;
static bool maintenance_writer_unavailable;

void test_enter(portMUX_TYPE *mux) { assert(*mux == 0); ++*mux; }
void test_leave(portMUX_TYPE *mux) { assert(*mux == 1); --*mux; }
void test_log(const char *tag, const char *format, ...) { (void)tag; (void)format; }
const char *esp_err_to_name(esp_err_t error) { (void)error; return "test error"; }
BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stack,
                                   void *arg, UBaseType_t priority, TaskHandle_t *handle, BaseType_t core)
{
    (void)name; (void)stack; (void)arg; (void)priority; (void)core;
    worker = fn;
    *handle = &worker;
    return pdPASS;
}
BaseType_t xTaskNotifyGive(TaskHandle_t handle) { assert(handle == &worker); return pdPASS; }
void vTaskDelay(TickType_t ticks) { (void)ticks; }
uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait)
{
    (void)clear; (void)wait;
    if(waits_left == 0) longjmp(yield_worker, 1);
    --waits_left;
    return 1;
}
static void poll_worker(unsigned rounds)
{
    waits_left = rounds;
    if(setjmp(yield_worker) == 0) worker(NULL);
}

static void append_fifo(const uint8_t *bytes, size_t n)
{
    assert(!fifo_locked && n <= sizeof(fifo) - fifo_size);
    memcpy(fifo + fifo_size, bytes, n);
    fifo_size += n;
}
static void put_bytes(const uint8_t *bytes, size_t n)
{
    append_fifo(bytes, n);
    tud_cdc_rx_cb(0);
}
static size_t encode(const char *text, uint8_t *wire, size_t capacity)
{
    size_t n = sv_usb_hdlc_encode(SV_USB_CONTROL_MESSAGE, text, strlen(text), wire, capacity);
    assert(n > 2);
    return n;
}
static void put(const char *text)
{
    uint8_t wire[100];
    size_t n = encode(text, wire, sizeof(wire));
    put_bytes(wire, n);
}
static void reopen(void)
{
    tud_cdc_line_state_cb(0, false, false);
    put("low");
    tud_cdc_line_state_cb(0, true, false);
    put("hello");
}
uint32_t tud_cdc_n_available(uint8_t itf) { assert(itf == 0); return (uint32_t)fifo_size; }
void tud_cdc_n_read_flush(uint8_t itf)
{
    assert(itf == 0 && !fifo_locked);
    fifo_size = 0;
}
uint32_t tud_cdc_n_read(uint8_t itf, void *buffer, uint32_t capacity)
{
    assert(itf == 0);
    size_t n = fifo_size < capacity ? fifo_size : capacity;
    memcpy(buffer, fifo, n);
    memmove(fifo, fifo + n, fifo_size - n);
    fifo_size -= n;
    return (uint32_t)n;
}
uint32_t sv_tud_cdc_read_if(uint8_t itf, void *buffer, uint32_t capacity,
                            bool (*accept)(void *), void *context)
{
    /* The replacement of the writer occurs at the moment when the worker has decided to read, but has not yet acquired the FIFO read lock. */
    if(reconnect_before_read) {
        reconnect_before_read = false;
        reopen();
    }
    if(lock_contended) return 0;
    assert(!fifo_locked);
    fifo_locked = true;
    uint32_t count = accept(context) ? tud_cdc_n_read(itf, buffer, capacity) : 0;
    fifo_locked = false;
    return count;
}

void usb_ctl1_receive(const uint8_t *data, size_t n)
{
    assert(usb_cdc_runtime_request_generation() == usb_cdc_runtime_connection_generation());
    size_t offset = strlen(received);
    assert(offset + n + 1 < sizeof(received));
    memcpy(received + offset, data, n);
    strcpy(received + offset + n, "|");
    if(n == 4 && memcmp(data, "flip", n) == 0) reopen();
}
bool usb_ctl1_platform_ready(void) { return true; }
bool usb_ctl1_poll(void) { return false; }
void usb_ctl1_reset(void) {}
void slashvibe_rx_uart_ota_bridge_disconnect(void) {}
void slashvibe_tx_usb_ota_bridge_disconnect(void) {}
bool slashvibe_rx_uart_ota_bridge_process(const usb_ota_bin_frame_t *frame, uint32_t generation)
{
    (void)frame; (void)generation; return false;
}
bool slashvibe_tx_usb_ota_bridge_process(const usb_ota_bin_frame_t *frame, uint32_t generation)
{
    (void)frame; (void)generation; return false;
}
bool slashvibe_mic_ota_active(void) { return false; }
bool usb_ota_session_runtime_is_active(void) { return false; }
bool usb_ota_session_runtime_abort_if_timed_out(void) { return false; }
void usb_ota_session_runtime_abort_with_event(void) { assert(false); }
void usb_ota_session_runtime_reset(void) { assert(false); }
bool usb_ota_session_runtime_begin(size_t bytes, const uint8_t *sha, size_t sha_size)
{
    assert(bytes == 512 && sha != NULL && sha_size == 32);
    ++ota_begins;
    return true;
}
bool usb_ota_session_runtime_write_chunk(size_t offset, const uint8_t *data, size_t size)
{
    (void)offset; (void)data; (void)size; assert(false); return false;
}
bool usb_ota_session_runtime_finish(void) { assert(false); return false; }
void usb_ota_session_runtime_get_status(usb_ota_session_runtime_status_t *status)
{
    *status = (usb_ota_session_runtime_status_t){.partition = "-"};
}
bool sv_partition_layout_read_sha256(uint8_t digest[32])
{
    memset(digest, 0xA5, 32);
    return true;
}
uint32_t sv_partition_layout_app_capacity(void) { return 0x7F0000U; }
esp_err_t sv_usb_frame_write_bound(uint8_t address, const void *body, size_t size,
                                   uint32_t generation, uint32_t timeout_ms,
                                   uint32_t (*current_generation)(void))
{
    assert(address == SV_USB_MAINTENANCE && generation == current_generation());
    assert(size <= sizeof(maintenance_reply) && timeout_ms != 0U);
    memcpy(maintenance_reply, body, size);
    maintenance_reply_size = size;
    return maintenance_writer_unavailable ? ESP_ERR_TIMEOUT : ESP_OK;
}
void sv_hostlink_capture_request(uint8_t type, uint16_t seq, uint32_t generation)
{
    (void)type; (void)seq; (void)generation; assert(false);
}
void slashvibe_hostlink_init(sv_hostlink_app_config_t config) { (void)config; }
void slashvibe_hostlink_cdc_disconnected(void) {}
void slashvibe_hostlink_cdc_timed_out(void) {}
void slashvibe_hostlink_cdc_set_suspended(bool suspended) { (void)suspended; }
void slashvibe_hostlink_device_frame(const uint8_t *data, size_t n) { (void)data; (void)n; assert(false); }
static void unused_event(void) {}
static void unused_flag(bool value) { (void)value; }
static bool can_enable(void) { return true; }
static bool controller_command_active(void) { return false; }
const sv_hostlink_maintenance_platform_t *sv_hostlink_maintenance_platform(void)
{
    static const sv_hostlink_maintenance_platform_t platform = {
        .set_periodic_suppressed = unused_flag,
        .controller_command_active = controller_command_active,
        .image_release_for_ota = can_enable,
        .image_abort = unused_event,
    };
    return &platform;
}
static bool debug(const char *line) { (void)line; assert(false); return false; }

static void request_maintenance(uint8_t type, uint16_t argument)
{
    uint8_t request[7 + 32] = {type, 1U, 0U, (uint8_t)argument, (uint8_t)(argument >> 8)};
    size_t request_size = type == USB_OTA_BIN_TYPE_OTA_BEGIN ? sizeof(request) : 7U;
    uint8_t wire[128];
    size_t size = sv_usb_hdlc_encode(SV_USB_MAINTENANCE, request, request_size, wire, sizeof(wire));
    assert(size > request_size);
    maintenance_reply_size = 0;
    put_bytes(wire, size);
    poll_worker(2);
    assert(maintenance_reply_size >= 4U && maintenance_reply[1] == type && maintenance_reply[2] == 1U);
}

static void expect(const char *want)
{
    if(strcmp(received, want) != 0) fprintf(stderr, "expected [%s], received [%s]\n", want, received);
    assert(strcmp(received, want) == 0);
    received[0] = 0;
}

static void check_ota_layout_gate(void)
{
    tud_cdc_line_state_cb(0, true, false);
    request_maintenance(USB_OTA_BIN_TYPE_HELLO, 0);
    assert(maintenance_reply_size == 8U && maintenance_reply[0] == 0x85U);
    assert((maintenance_reply[6] & (USB_OTA_BIN_CAPABILITY_LAYOUT | 0x08U)) == 0U);

    maintenance_writer_unavailable = true;
    request_maintenance(USB_OTA_BIN_TYPE_HELLO, USB_OTA_BIN_LAYOUT_QUERY);
    maintenance_writer_unavailable = false;
    request_maintenance(USB_OTA_BIN_TYPE_OTA_BEGIN, 512);
    assert(maintenance_reply[0] == 0x81U && ota_begins == 0);

    request_maintenance(USB_OTA_BIN_TYPE_HELLO, USB_OTA_BIN_LAYOUT_QUERY);
    assert(maintenance_reply_size == 44U + strlen(CONFIG_SLASHVIBE_BOARD_PROFILE_NAME));
    assert(maintenance_reply[0] == 0x85U && (maintenance_reply[6] & 0x88U) == 0x80U);
    assert(memcmp(maintenance_reply + 8, (uint8_t[]){0U, 0U, 0x7FU, 0U}, 4) == 0);
    for(size_t offset = 12; offset < 44; ++offset) assert(maintenance_reply[offset] == 0xA5U);
    assert(memcmp(maintenance_reply + 44U, CONFIG_SLASHVIBE_BOARD_PROFILE_NAME,
                  strlen(CONFIG_SLASHVIBE_BOARD_PROFILE_NAME)) == 0);
    request_maintenance(USB_OTA_BIN_TYPE_OTA_BEGIN, 512);
    assert(maintenance_reply[0] == 0x80U && ota_begins == 1U);

    uint32_t previous = usb_cdc_runtime_connection_generation();
    reopen();
    poll_worker(2);
    expect("hello|");
    assert(usb_cdc_runtime_connection_generation() == previous + 1U);
    request_maintenance(USB_OTA_BIN_TYPE_OTA_STATUS, 0);
    assert(maintenance_reply[0] == 0x82U);
    request_maintenance(USB_OTA_BIN_TYPE_OTA_BEGIN, 512);
    assert(maintenance_reply[0] == 0x81U && ota_begins == 1U);
}

int main(void)
{
    const usb_cdc_dispatcher_ops_t dispatch = {
        .debug_line = debug, .maintenance = usb_ota_binary_adapter_receive,
        .maintenance_timeout = usb_ota_binary_adapter_timeout,
        .binary_reset = usb_ota_binary_adapter_reset,
        .binary_early_maintenance_only = usb_ota_binary_adapter_set_early_maintenance_only,
        .binary_enable_hostlink = usb_ota_binary_adapter_try_enable_hostlink,
        .hall_poll = unused_event, .tx_upgrade_poll = unused_event, .set_periodic_suppressed = unused_flag,
    };
    const usb_cdc_runtime_ops_t ops = {
        .receive = usb_cdc_dispatcher_process_bytes, .poll = usb_cdc_dispatcher_poll,
        .disconnect = usb_cdc_dispatcher_disconnect, .set_suspended = usb_cdc_dispatcher_set_suspended,
        .hostlink_timeout = usb_cdc_dispatcher_hostlink_timeout, .try_enable_hostlink = usb_cdc_dispatcher_try_enable_hostlink,
    };
    assert(usb_cdc_dispatcher_init_early_maintenance((sv_hostlink_app_config_t){0}, &dispatch) == ESP_OK);
    assert(usb_cdc_runtime_start(&ops, NULL) == ESP_OK);

    bsp_usb_cdc_rx_mounted(false);
    unsigned initial = usb_cdc_runtime_connection_generation();
    put("implicit"); /* Hosts that never report DTR can still input. */
    poll_worker(1);
    expect("implicit|");
    put("before first high");
    tud_cdc_line_state_cb(0, false, false); /* The initialization report is not a falling edge. */
    tud_cdc_line_state_cb(0, true, false);
    poll_worker(1);
    expect("before first high|");
    assert(usb_cdc_runtime_connection_generation() == initial);
    uint8_t old[100];
    size_t old_size = encode("old", old, sizeof(old));
    put_bytes(old, old_size / 2);
    poll_worker(1);
    put_bytes(old + old_size / 2, old_size - old_size / 2);
    put("queued old frame");
    unsigned previous = usb_cdc_runtime_connection_generation();
    tud_cdc_line_state_cb(0, false, false);
    assert(usb_cdc_runtime_connection_generation() == previous + 1);
    tud_cdc_line_state_cb(0, false, true);
    assert(usb_cdc_runtime_connection_generation() == previous + 1);
    put("closed");
    poll_worker(3); /* Only the first round of handling disconnect notifications is required. */
    expect("");
    /* The last OUT with low DTR has been sent to the FIFO. Before the RX notification is sent, the port is reopened first. */
    size_t late = encode("late", old, sizeof(old));
    append_fifo(old, late);
    tud_cdc_line_state_cb(0, true, false);
    put("first");
    tud_cdc_line_state_cb(0, true, true); /* Only RTS-related changes. */
    poll_worker(2);
    expect("first|");

    lock_contended = true;
    put("retained");
    poll_worker(1);
    expect("");
    lock_contended = false;
    poll_worker(1);
    expect("retained|");

    put("before lock");
    reconnect_before_read = true;
    poll_worker(3);
    expect("hello|");

    put("flip");
    put("stale in same batch");
    poll_worker(3);
    expect("flip|hello|");

    uint8_t split[100];
    size_t split_size = encode("left~right", split, sizeof(split));
    put_bytes(split, split_size / 2);
    poll_worker(1);
    previous = usb_cdc_runtime_connection_generation();
    usb_cdc_runtime_notify_suspended(true);
    put_bytes(split + split_size / 2, split_size - split_size / 2);
    poll_worker(2);
    expect("");
    usb_cdc_runtime_notify_suspended(false);
    poll_worker(2);
    expect("left~right|");
    assert(usb_cdc_runtime_connection_generation() == previous);
    /* TinyUSB resets the hardware FIFO for endpoint reconfiguration; the BSP also needs to reset the decoding state from the last mount. */
    put_bytes(split, split_size / 2);
    poll_worker(1);
    bsp_usb_cdc_rx_mounted(true);
    assert(usb_cdc_runtime_connection_generation() == previous + 1);
    put_bytes(split + split_size / 2, split_size - split_size / 2);
    put("remount");
    poll_worker(3);
    expect("remount|");

    previous = usb_cdc_runtime_connection_generation();
    bsp_usb_cdc_rx_detached();
    assert(usb_cdc_runtime_connection_generation() == previous + 1);
    put("detached");
    poll_worker(2);
    expect("");
    bsp_usb_cdc_rx_mounted(false);
    put("attached");
    poll_worker(2);
    expect("attached|");
    check_ota_layout_gate();
    puts("CDC FIFO reconnect and per-frame generation checks passed");
}
