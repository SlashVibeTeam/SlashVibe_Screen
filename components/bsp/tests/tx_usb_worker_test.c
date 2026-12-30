/* Advance the test clock whenever the worker waits. Only the driver and scheduler are mocked. */
#include "tx_usb_test_ports.h"
#include "slashvibe_wire.h"
#include <stdio.h>
#include <stdlib.h>
#include "runtime.c"

static uint64_t s_ms = 20;
static bool s_powered = true;
static unsigned s_busy_closes = 2;
static unsigned s_close_latency_ms;
static unsigned s_opens, s_closes, s_writes, s_pairs, s_acks, s_ends;
static uint32_t s_request;
static uint8_t s_channel;
static const uint8_t s_pair[8] = {1, 2, 3, 4, 5, 6, 7, 8};
static const uint8_t s_control_data[4] = {0xa2, 0x00, 0xff, 0x41};
static const uint8_t s_control_reply[4] = {0xb0, 0x01, 0x00, 0xff};
static const uint8_t s_full_payload[32] = {0xa3, 0, 0xff, [31] = 0x55};
static const uint8_t s_ping[4] = {0x1e, 3, 0xa5, 0x5a};
static const uint8_t s_pong[4] = {0x1f, 3, 0xa5, 0x5a};
static enum {
    CTRL_DISABLED, CTRL_REPLY, CTRL_SILENT, CTRL_STALLED, CTRL_CANCEL_QUEUED, CTRL_CANCEL_SENT,
    CTRL_DELAYED, CTRL_ACK_PARSED, CTRL_ACK_BUFFERED, CTRL_ACK_OTHER_HOST, CTRL_DISCONNECT,
    CTRL_ACK_POWER_LOSS
} s_control_case;
static const uint8_t *s_control_payload, *s_expected_reply;
static uint16_t s_control_length, s_reply_length;
static unsigned s_background_pings;
static connection_timers_t s_timers;
static uint16_t s_host_sequence, s_wire_sequence;
static uint16_t s_reply_sequence;
static uint32_t s_host_generation = 7;
static uint64_t s_control_deadline;
static void notify_disconnect(void);

static int64_t esp_timer_get_time(void)
{
    return s_ms * 1000;
}

void board_pogo_power_get_status(board_pogo_power_status_t *out)
{
    *out = (board_pogo_power_status_t){.supported = true, .initialized = true,
                                       .output_enabled = s_powered};
}

static esp_err_t open_device(cdc_acm_dev_hdl_t *out)
{
    assert(!s_lock);
    if (++s_opens == 1) {
        assert(s_ms == 80); /* 50 ms stabilization, sampled in 20 ms steps. */
        return ESP_ERR_TIMEOUT;
    }
    assert(s_opens != 2 || s_ms == 340); /* 250 ms backoff. */
    *out = &s_opens;
    return ESP_OK;
}

static esp_err_t close_device(cdc_acm_dev_hdl_t device)
{
    assert(!s_lock && device == &s_opens);
    ++s_closes;
    if (s_busy_closes) {
        --s_busy_closes;
        s_ms += s_close_latency_ms;
        return ESP_ERR_NOT_FINISHED;
    }
    return ESP_OK;
}

static void reply(uint8_t channel, uint16_t sequence, const uint8_t *data, size_t n)
{
    uint8_t wire[SLASHVIBE_AW_UART_RX_MAX_WIRE];
    size_t length;
    if (channel == SLASHVIBE_AW_UART_CHANNEL_CONTROL) {
        assert(slashvibe_aw_uart_control_frame_encode(sequence, data, n, wire, sizeof(wire), &length));
    } else {
        assert(slashvibe_aw_uart_frame_encode(channel, sequence, data, n, wire, sizeof(wire), &length));
    }
    assert(cdc_rx(wire, length, NULL));
}

static esp_err_t write_device(cdc_acm_dev_hdl_t device, const uint8_t *wire, size_t n, uint32_t ms)
{
    assert(!s_lock && device == &s_opens && !s_channel && n && wire[n - 1] == 0);
    uint8_t buf[SLASHVIBE_AW_UART_TX_MAX_DECODED];
    size_t size;
    assert(slashvibe_wire_cobs_decode(wire, n - 1, buf, sizeof(buf), &size) && size >= 11);
    ++s_writes;
    s_channel = buf[1];
    uint16_t sequence = buf[2] | (buf[3] << 8);
    if (s_control_payload && !s_session.status.ping_pending) {
        assert(s_channel == 1 && sequence && size == 10u + s_control_length);
        assert(buf[4] == s_control_length && !buf[5]);
        assert(!s_host_sequence || s_host_sequence == sequence);
        s_wire_sequence = sequence;
        assert(!memcmp(buf + 6, s_control_payload, s_control_length));
        assert(ms && ms <= CONFIG_SLASHVIBE_TX_USB_PING_TIMEOUT_MS && s_ms + ms <= s_control_deadline);
        assert(bsp_mic_tx_usb_control_connected());
        assert(slashvibe_tx_usb_runtime_pair_claim() != ESP_OK);
        const uint8_t query = SLASHVIBE_TX_USB_OTA_OP_QUERY;
        assert(slashvibe_tx_usb_runtime_send_ota(&query, 1) != ESP_OK);
        if (s_control_case == CTRL_CANCEL_SENT) {
            ++s_host_generation;
        } else if (s_control_case == CTRL_DISCONNECT) {
            notify_disconnect();
            reply(1, sequence, s_expected_reply, s_reply_length); /* Ignore data after disconnect. */
        } else if (s_control_case == CTRL_ACK_POWER_LOSS) {
            /* POGO power can drop after the reply is queued but before the worker wakes. */
            reply(1, sequence, s_expected_reply, s_reply_length);
            s_powered = false;
        } else if (s_control_case == CTRL_ACK_PARSED || s_control_case == CTRL_ACK_BUFFERED ||
                   s_control_case == CTRL_ACK_OTHER_HOST) {
            /* Batch two 44-byte replies so the matching frame crosses a 64-byte worker read. */
            if (s_control_case == CTRL_ACK_BUFFERED) {
                reply(1, sequence + 1, s_full_payload, sizeof(s_full_payload));
            }
            reply(1, sequence, s_expected_reply, s_reply_length);
            if (s_control_case == CTRL_ACK_BUFFERED) {
                notify_disconnect();
            }
        } else {
            /* Inject a wrong token and sequence, then deliver the valid reply in the next USB read. */
            reply(1, sequence, (uint8_t[]){0x1f, 0x79, 0xa5, 0x5a}, 4);
            reply(1, sequence + 1, (uint8_t[]){0xff, 1, 2, 3}, 4);
            if (s_control_case == CTRL_REPLY || s_control_case == CTRL_DELAYED) {
                s_reply_sequence = sequence;
            }
        }
    } else if (s_channel == SLASHVIBE_AW_UART_CHANNEL_OTA) {
        assert(ms == SV_MIC_OTA_WRITE_TIMEOUT_MS);
        if (buf[6] == SLASHVIBE_TX_USB_OTA_OP_END) {
            ++s_ends;
            return ESP_ERR_TIMEOUT;
        }
        assert(buf[6] == SLASHVIBE_TX_USB_OTA_OP_QUERY);
        reply(s_channel, sequence, (uint8_t[13]){SLASHVIBE_TX_USB_OTA_OP_STATUS}, 13);
    } else {
        assert(ms == CONFIG_SLASHVIBE_TX_USB_PING_TIMEOUT_MS);
        if (s_channel == SLASHVIBE_AW_UART_CHANNEL_CONTROL) {
            assert(size == 14 && buf[6] == SLASHVIBE_TX_USB_PING_REQUEST);
            ++s_background_pings;
            reply(s_channel, sequence, (uint8_t[]){0x1f, buf[7], 0xa5, 0x5a}, 4);
        } else if (s_channel == SLASHVIBE_AW_UART_CHANNEL_WIRED_PAIR) {
            assert(!memcmp(buf + 6, s_pair, 8));
            assert(cdc_rx(wire, n, NULL) && cdc_rx(wire, n, NULL));
        }
    }
    return ESP_OK;
}

static bool on_pair(const uint8_t *payload, void *context)
{
    assert(!s_lock && !context && !memcmp(payload, s_pair, 8));
    return ++s_pairs == 1; /* Simulate a full application queue on the second message. */
}

static void on_ota(const slashvibe_tx_usb_ota_status_t *status, uint32_t id, void *context)
{
    assert(!s_lock && !context && id == s_request && id && status->valid);
    ++s_acks;
}

static void log_line(const char *fmt, ...)
{
    assert(!s_lock && fmt);
}

static bool idle(void)
{
    return false;
}

static bool host_is_current(uint32_t generation)
{
    assert(!s_lock);
    return generation == s_host_generation;
}

static void pump_worker(void)
{
    tx_usb_send_t tx;
    if (!service_connection(&s_timers)) {
        return;
    }
    drain_received();
    if ((s_control_case == CTRL_ACK_PARSED || s_control_case == CTRL_ACK_OTHER_HOST) &&
        s_control.issued && s_session.control.reply.sequence) {
        /* Disconnect TX after parsing the reply but before the waiting task can collect it. */
        notify_disconnect();
        assert(!service_connection(&s_timers));
        if (s_control_case == CTRL_ACK_OTHER_HOST) {
            ++s_host_generation;
        }
        return;
    }
    if (s_reply_sequence && (s_control_case != CTRL_DELAYED || s_ms + 2 >= s_control_deadline)) {
        /* TX generates PONG sequence numbers. Other channel 1 replies echo the P4 sequence. */
        reply(1, s_reply_sequence + (s_control_payload == s_ping ? 2 : 0),
              s_expected_reply, s_reply_length);
        s_reply_sequence = 0;
    }
    if (prepare_send(&tx)) {
        transmit_prepared(&tx);
    }
    s_channel = 0;
}

static void vTaskDelay(unsigned ticks)
{
    assert(!s_lock && ticks == 1 && s_control_payload && s_ms < s_control_deadline);
    ++s_ms;
    if (s_control_case == CTRL_CANCEL_QUEUED) {
        ++s_host_generation;
    }
    if (s_control_case != CTRL_STALLED) {
        pump_worker();
    }
}

static void check_exchange(const uint8_t *data, uint16_t length, const uint8_t *expected,
                           uint16_t reply_length, unsigned budget, esp_err_t result, bool sent)
{
    slashvibe_tx_usb_control_frame_t request = {
        .sequence = s_host_sequence, .payload_length = length,
    }, response = {0};
    if (length <= sizeof(request.payload)) {
        memcpy(request.payload, data, length);
    }
    const unsigned before = s_writes - s_background_pings;
    bool issued = !sent;
    s_control_payload = data;
    s_control_length = length;
    s_expected_reply = expected;
    s_reply_length = reply_length;
    s_control_deadline = s_ms + budget;
    assert(bsp_mic_tx_usb_control_exchange(&request, (uint32_t)s_control_deadline,
        s_host_generation, host_is_current, &response, &issued) == result);
    s_control_payload = NULL;
    assert(issued == sent && s_writes - s_background_pings == before + sent && !s_reply_sequence);
    if (result == ESP_OK) {
        assert(response.sequence == s_wire_sequence + (data == s_ping ? 2 : 0));
        assert(response.payload_length == reply_length);
        assert(!memcmp(response.payload, expected, reply_length));
    } else {
        assert(!response.sequence);
    }
}

static void check_control(const uint8_t data[4], unsigned budget, esp_err_t result, bool sent)
{
    check_exchange(data, 4, data == s_ping ? s_pong : s_control_reply, 4, budget, result, sent);
}

static void reconnect(void)
{
    assert(!s_cdc && !bsp_mic_tx_usb_control_connected());
    s_ms += TX_USB_OPEN_RETRY_INITIAL_MS;
    assert(service_connection(&s_timers) && s_cdc && !bsp_mic_tx_usb_control_connected());
    for (unsigned i = 0; i < SLASHVIBE_TX_USB_HANDSHAKE_REPLIES; ++i) {
        assert(slashvibe_tx_usb_runtime_request_ping() == ESP_OK);
        pump_worker();
    }
    pump_worker();
    assert(bsp_mic_tx_usb_control_connected());
}

static void test_control(void)
{
    assert(bsp_mic_tx_usb_control_connected());
    check_control(s_pong, 20, ESP_ERR_INVALID_ARG, false);
    check_control((uint8_t[]){0x1e, 1, 0xa5, 0}, 20, ESP_ERR_INVALID_ARG, false);
    check_exchange(s_control_data, 0, NULL, 0, 100, ESP_ERR_INVALID_ARG, false);
    check_exchange(s_full_payload, 33, NULL, 0, 100, ESP_ERR_INVALID_ARG, false);
    check_control(s_control_data, 0, ESP_ERR_TIMEOUT, false);
    check_control(s_control_data, 1, ESP_ERR_TIMEOUT, false);
    check_control(s_control_data, 3001, ESP_ERR_INVALID_ARG, false);
    assert(slashvibe_tx_usb_runtime_pair_claim() == ESP_OK);
    assert(bsp_mic_tx_usb_control_connected());
    check_control(s_control_data, 20, ESP_ERR_NOT_FINISHED, false);
    slashvibe_tx_usb_runtime_pair_release();
    const uint8_t query = SLASHVIBE_TX_USB_OTA_OP_QUERY;
    assert(slashvibe_tx_usb_runtime_send_ota_tracked(&query, 1, &s_request) == ESP_OK);
    check_control(s_control_data, 20, ESP_ERR_NOT_FINISHED, false);
    pump_worker();
    pump_worker();
    assert(s_acks == 1);
    s_host_sequence = 0x1234;
    check_control(s_ping, 20, ESP_OK, true);
    check_control(s_control_data, 20, ESP_OK, true);
    check_control(s_control_data, 20, ESP_ERR_INVALID_ARG, false);
    s_host_sequence = 0;
    check_control(s_control_data, 20, ESP_OK, true);
    s_control_case = CTRL_STALLED;
    const unsigned before = s_writes;
    check_control(s_control_data, 20, ESP_ERR_TIMEOUT, false);
    pump_worker();
    assert(s_writes == before);
    s_control_case = CTRL_SILENT;
    s_host_sequence = 0x1236;
    check_control(s_control_data, 20, ESP_ERR_TIMEOUT, true);
    check_control(s_control_data, 20, ESP_ERR_INVALID_ARG, false);
    s_host_sequence = 0;
    check_control(s_ping, 20, ESP_ERR_TIMEOUT, true);
    assert(s_ms == s_control_deadline);
    check_control(s_ping, 20, ESP_ERR_NOT_FINISHED, false);
    /* The handshake used 1 and 2. The next heartbeat must skip a pending passthrough token of 3. */
    assert(slashvibe_tx_usb_runtime_request_ping() == ESP_OK);
    pump_worker();
    assert(s_session.status.ping_replies == 2 && s_session.status.ping_pending);
    assert(s_session.pending_inner_sequence != s_ping[1]);
    pump_worker();
    assert(s_session.status.ping_replies == 3);
    s_control_case = CTRL_CANCEL_QUEUED;
    check_control(s_control_data, 20, ESP_ERR_INVALID_STATE, false);
    s_control_case = CTRL_CANCEL_SENT;
    check_control(s_control_data, 20, ESP_ERR_INVALID_STATE, true);
    s_control_case = CTRL_REPLY;
    check_control(s_control_data, 20, ESP_OK, true);
    check_exchange(s_full_payload, 32, s_control_reply, 1, 100, ESP_OK, true);
    s_control_case = CTRL_DELAYED;
    const unsigned replies = s_session.status.ping_replies;
    check_exchange(s_control_data, 1, s_full_payload, 32, 3000, ESP_OK, true);
    assert(s_session.status.ping_replies >= replies + 2);
    s_control_case = CTRL_SILENT;
    check_exchange(s_full_payload, 32, NULL, 0, 3000, ESP_ERR_TIMEOUT, true);
    s_busy_closes = 0;
    s_control_case = CTRL_ACK_BUFFERED;
    check_exchange(s_control_data, 3, s_full_payload, 32, 100, ESP_OK, true);
    reconnect();
    s_control_case = CTRL_ACK_PARSED;
    check_control(s_control_data, 100, ESP_OK, true);
    reconnect();
    s_control_case = CTRL_ACK_OTHER_HOST;
    check_control(s_control_data, 100, ESP_ERR_INVALID_STATE, true);
    reconnect();
    s_control_case = CTRL_DISCONNECT;
    check_control(s_control_data, 20, ESP_ERR_INVALID_STATE, true);
    assert(!bsp_mic_tx_usb_control_connected());
    reconnect();
    s_control_case = CTRL_ACK_POWER_LOSS;
    check_exchange(s_control_data, 3, s_full_payload, 32, 100, ESP_OK, true);
    assert(!s_cdc && !bsp_mic_tx_usb_control_connected());
    printf("PASS V%d USB control: PONG, variable payload, maintenance, timeout, ACK and disconnect\n",
           CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL ? 7 : 6);
}

static void worker_wait(unsigned ticks)
{
    assert(!s_lock && ticks == 20);
    switch (s_ms) {
    case 340:
        assert(s_channel == SLASHVIBE_AW_UART_CHANNEL_CONTROL);
        assert(slashvibe_tx_usb_runtime_request_ping() == ESP_OK);
        break;
    case 380:
        assert(s_session.status.protocol_ready);
        if (s_control_case != CTRL_DISABLED) {
            test_control();
            exit(0);
        }
        assert(slashvibe_tx_usb_runtime_pair_claim() == ESP_OK);
        assert(slashvibe_tx_usb_runtime_send_pair(s_pair) == ESP_OK);
        assert(slashvibe_tx_usb_runtime_request_ping() == ESP_OK);
        break;
    case 400:
        assert(s_channel == SLASHVIBE_AW_UART_CHANNEL_WIRED_PAIR && !s_pair_inflight);
        break;
    case 420:
        assert(s_channel == SLASHVIBE_AW_UART_CHANNEL_CONTROL);
        assert(s_pairs == 2 && s_status.pair_queue_drops == 1);
        slashvibe_tx_usb_runtime_pair_release();
        assert(slashvibe_tx_usb_runtime_request_log() == ESP_OK);
        assert(slashvibe_tx_usb_runtime_request_ping() == ESP_OK);
        assert(slashvibe_tx_usb_runtime_send_ota_tracked(
            (uint8_t[]){SLASHVIBE_TX_USB_OTA_OP_QUERY}, 1, &s_request) == ESP_OK);
        break;
    case 440:
        assert(s_channel == SLASHVIBE_AW_UART_CHANNEL_OTA && !s_acks);
        break;
    case 460:
        assert(s_channel == SLASHVIBE_AW_UART_CHANNEL_CONTROL && s_acks == 1);
        break;
    case 480:
        assert(s_channel == SLASHVIBE_AW_UART_CHANNEL_DEBUG_LOG);
        assert(slashvibe_tx_usb_runtime_send_ota_tracked(
            (uint8_t[]){SLASHVIBE_TX_USB_OTA_OP_END}, 1, &s_request) == ESP_OK);
        break;
    case 500:
        assert(s_ends == 1 && s_status.last_ota_send_failure.request_id == s_request);
        assert(s_status.last_ota_send_failure.result == ESP_ERR_TIMEOUT);
        break;
    case 560:
        assert(s_closes == 2 && s_status.session.disconnects == 1);
        break;
    case 580:
        assert(s_closes == 3 && !s_cdc);
        break;
    case 600:
        assert(s_opens == 3 && s_ends == 1 && s_acks == 1 && s_writes == 8);
        assert(slashvibe_tx_usb_runtime_request_ping() == ESP_OK);
        break;
    case 640:
        assert(slashvibe_tx_usb_runtime_request_ping() == ESP_OK);
        break;
    case 680:
        assert(s_session.status.protocol_ready);
        assert(slashvibe_tx_usb_runtime_pair_claim() == ESP_OK);
        assert(slashvibe_tx_usb_runtime_send_pair(s_pair) == ESP_OK);
        slashvibe_tx_usb_runtime_pair_release();
        break;
    case 700:
        assert(!s_channel && !s_pair_inflight); /* Discard pairing requests from an old generation. */
        assert(slashvibe_tx_usb_runtime_request_log() == ESP_OK);
        assert(slashvibe_tx_usb_runtime_request_shipping(SLASHVIBE_TX_USB_SHIP_QUERY) ==
               (SLASHVIBE_TX_USB_SHIPPING_SUPPORTED ? ESP_OK : ESP_ERR_NOT_SUPPORTED));
        break;
    case 720:
        assert(s_channel == (SLASHVIBE_TX_USB_SHIPPING_SUPPORTED
            ? SLASHVIBE_AW_UART_CHANNEL_SHIPPING : SLASHVIBE_AW_UART_CHANNEL_DEBUG_LOG));
        assert(s_ends == 1);
        printf("PASS V%d USB worker: reopen, handshake, pair, PING, LOG, shipping, OTA END\n",
               CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL ? 7 : 6);
        exit(0);
    }
    s_channel = 0;
    s_ms += ticks;
}

static void notify_disconnect(void)
{
    const cdc_acm_host_dev_event_data_t event = {.type = CDC_ACM_HOST_DEVICE_DISCONNECTED};
    cdc_event(&event, NULL);
}

/* Early wakes and repeated disconnects must preserve the current close deadline. */
static void check_close_schedule(connection_timers_t *timers)
{
    static const unsigned delays[] = {20, 40, 80, 160, 320, 500, 500};
    const unsigned count = sizeof(delays) / sizeof(delays[0]);
    const unsigned opens = s_opens;
    const unsigned closes = s_closes;
    s_busy_closes = count;
    assert(!service_connection(timers));
    assert(s_closes == closes + 1);
    const uint32_t generation = s_pair_generation;
    for (unsigned i = 0; i < count; ++i) {
        s_ms += delays[i] - 1;
        if (i == 3) {
            notify_disconnect();
        }
        const unsigned notifications = s_notifications;
        assert(!service_connection(timers));
        assert(s_closes == closes + i + 1 && s_cdc && atomic_load(&s_close_pending));
        assert(s_notifications == notifications);
        ++s_ms;
        assert(!service_connection(timers));
        assert(s_closes == closes + i + 2 && s_opens == opens);
        assert(s_pair_generation == generation);
    }
    assert(!s_cdc && !atomic_load(&s_close_pending));
}

static void test_close_backoff(void)
{
    connection_timers_t timers = {0};
    assert(service_connection(&timers));
    s_ms = 80;
    assert(service_connection(&timers) && !s_cdc);
    s_ms = 340;
    assert(service_connection(&timers) && s_cdc);

    /* The first retry crosses the 32-bit millisecond wrap. */
    s_ms = UINT32_MAX - 19u;
    s_powered = false;
    check_close_schedule(&timers);

    s_powered = true;
    assert(service_connection(&timers) && !s_cdc);
    s_ms += CONFIG_SLASHVIBE_TX_USB_VBUS_STABLE_MS;
    assert(service_connection(&timers) && s_cdc);

    /* Reopening after unplugging still uses its own 250 ms delay. */
    notify_disconnect();
    assert(!service_connection(&timers) && !s_cdc);
    s_ms += 249;
    assert(service_connection(&timers) && !s_cdc);
    ++s_ms;
    assert(service_connection(&timers) && s_cdc && s_opens == 4);

    /* Start backoff after a failed driver call, regardless of its duration. */
    s_close_latency_ms = 35;
    assert(slashvibe_tx_usb_runtime_stop() == ESP_OK);
    check_close_schedule(&timers);
    s_ms += 1000;
    assert(!service_connection(&timers) && s_opens == 4 && !s_cdc);
    printf("PASS V%d USB close backoff: power loss, stop, duplicate events, wrap and reset\n",
           CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL ? 7 : 6);
}

static slashvibe_tx_usb_dock_state_t dock_after(connection_timers_t *timers, unsigned ms)
{
    for (unsigned i = 0; i < ms; i += TX_USB_WORKER_PERIOD_MS) {
        s_ms += TX_USB_WORKER_PERIOD_MS;
        (void)service_connection(timers);
    }
    slashvibe_tx_usb_dock_t dock;
    slashvibe_tx_usb_runtime_get_dock(&dock);
    return dock.state;
}

/* The worker must keep judging the dock before maintenance activates the TX link. */
static void test_dock(void)
{
    connection_timers_t timers = {0};
    assert(slashvibe_tx_usb_runtime_prepare() == ESP_OK);
    assert(dock_after(&timers, 100) == SLASHVIBE_TX_USB_DOCK_UNKNOWN);
    assert(dock_after(&timers, 2000) == SLASHVIBE_TX_USB_DOCK_UNDOCKED);
    s_host_devices = 1;
    assert(dock_after(&timers, 500) == SLASHVIBE_TX_USB_DOCK_DOCKED);
    s_powered = false;
    assert(dock_after(&timers, 100) == SLASHVIBE_TX_USB_DOCK_UNKNOWN);
    s_powered = true;
    assert(dock_after(&timers, 500) == SLASHVIBE_TX_USB_DOCK_DOCKED);
    s_host_devices = 0;
    assert(dock_after(&timers, 500) == SLASHVIBE_TX_USB_DOCK_UNDOCKED);
    assert(!s_opens);
    printf("PASS V%d dock state from the idle USB worker\n",
           CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL ? 7 : 6);
}

int main(int argc, char **argv)
{
    s_platform.other_maintenance_active = idle;
    s_platform.write_formatted = log_line;
    if (argc == 2 && !strcmp(argv[1], "--dock")) {
        test_dock();
        return 0;
    }
    assert(slashvibe_tx_usb_runtime_init() == ESP_OK);
    if (argc == 2 && !strcmp(argv[1], "--backoff")) {
        test_close_backoff();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--control")) {
        s_control_case = CTRL_REPLY;
        assert(!bsp_mic_tx_usb_control_connected());
        check_control(s_control_data, 20, ESP_ERR_INVALID_STATE, false);
    }
    slashvibe_tx_usb_runtime_set_pair_callback(on_pair, NULL);
    slashvibe_tx_usb_runtime_set_ota_status_callback(on_ota, NULL);
    tx_usb_worker(NULL);
    return 1;
}
