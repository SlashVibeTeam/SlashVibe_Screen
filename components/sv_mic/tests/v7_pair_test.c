/* Exercise Mac commands, pairing relay, peer confirmation and TX USB encoding across capabilities.
 * Use synchronous stubs in place of the hardware worker and physical pairing. */
#include "slashvibe_ac710_pair.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "slashvibe_command_catalog.h"
#include "slashvibe_tx_usb_command.h"
#include "slashvibe_tx_usb_session.h"
#include "slashvibe_wire.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static slashvibe_ac710_pair_bridge_t s_bridge;
static uint8_t s_last[2][8];
static unsigned s_sent[2];
static char s_reply[512];

static bool capture(void *ctx, slashvibe_ac710_peer_t peer, const uint8_t payload[8])
{
    (void)ctx;
    assert(peer == SLASHVIBE_AC710_PEER_TX_USB || peer == SLASHVIBE_AC710_PEER_RX_UART);
    ++s_sent[peer];
    memcpy(s_last[peer], payload, 8);
    return true;
}

esp_err_t slashvibe_ac710_pair_runtime_start_with_hall_range(uint32_t mv)
{
    return slashvibe_ac710_pair_bridge_start_with_hall_range(&s_bridge, 0x1234, 0, mv)
        ? ESP_OK : ESP_ERR_INVALID_ARG;
}

void slashvibe_ac710_pair_runtime_get_status(slashvibe_ac710_pair_runtime_status_t *out)
{
    *out = (slashvibe_ac710_pair_runtime_status_t){
        .state = SLASHVIBE_AC710_PAIR_RUNTIME_COMPLETE,
        .rx_confirmed = s_bridge.rx_complete,
        .tx_confirmed = s_bridge.tx_complete,
        .requested_hall_range_mv = SLASHVIBE_AC710_PAIR_HALL_RANGE_DEFAULT_MV,
    };
}

static void emit(const char *line, void *ctx)
{
    (void)ctx;
    assert(strlen(line) < sizeof(s_reply));
    strcpy(s_reply, line);
}

static esp_err_t command(const char *arg)
{
    const slashvibe_debug_command_io_t io = {.emit = emit};
    s_reply[0] = '\0';
    return slashvibe_tx_usb_command_run(arg, &io, NULL);
}

static void test_pair(void)
{
    const slashvibe_ac710_peer_t tx = SLASHVIBE_AC710_PEER_TX_USB;
    const slashvibe_ac710_peer_t rx = SLASHVIBE_AC710_PEER_RX_UART;
    const uint8_t start[8] = {1, 1, 0x34, 0x12};
    const uint8_t code[8] = {1, 2, 0x34, 0x12, 1, 2, 3, 4};
    const uint8_t ready[8] = {1, 4, 0x34, 0x12, 3};
    const uint8_t ack[8] = {1, 3, 0x34, 0x12, 5};
    const uint8_t done[8] = {1, 4, 0x34, 0x12, 5};
    slashvibe_ac710_pair_bridge_init(&s_bridge, capture, NULL);
    assert(command("PAIR 3291") == ESP_ERR_INVALID_ARG);
#if !CONFIG_SLASHVIBE_TX_HALL
    assert(command("PAIR 15") == ESP_ERR_INVALID_ARG);
    assert(strstr(s_reply, "queued=0"));
    assert(!slashvibe_ac710_pair_bridge_start_with_hall_range(&s_bridge, 1, 0, 1));
#endif
    assert(s_sent[tx] == 0 && s_sent[rx] == 0);
    assert(command("PAIR") == ESP_OK);
    assert(strcmp(s_reply, "SVDBG:TXUSB PAIR queued=1 result=ESP_OK") == 0);
    assert(memcmp(s_last[tx], start, 8) == 0 && memcmp(s_last[rx], start, 8) == 0);
    slashvibe_ac710_pair_bridge_tick(&s_bridge, 300);
    assert(s_sent[tx] == 2 && s_sent[rx] == 2);
    assert(memcmp(s_last[tx], start, 8) == 0 && memcmp(s_last[rx], start, 8) == 0);
    assert(slashvibe_ac710_pair_bridge_receive(&s_bridge, rx, ready, 8, 301));
    assert(slashvibe_ac710_pair_bridge_receive(&s_bridge, tx, code, 8, 302));
    assert(memcmp(s_last[rx], code, 8) == 0);
    assert(slashvibe_ac710_pair_bridge_receive(&s_bridge, rx, ack, 8, 303));
    assert(memcmp(s_last[tx], ack, 8) == 0);
    assert(s_bridge.state == SLASHVIBE_AC710_PAIR_RUNNING);
    assert(slashvibe_ac710_pair_bridge_receive(&s_bridge, tx, done, 8, 304));
    assert(s_bridge.state == SLASHVIBE_AC710_PAIR_COMPLETE && !s_bridge.have_pair_code);
    assert(command("PAIR_STATUS") == ESP_OK);
    assert(strstr(s_reply, "state=COMPLETE active=0 rx_confirmed=1 tx_confirmed=1"));
#if !CONFIG_SLASHVIBE_TX_HALL
    assert(!strstr(s_reply, "requested_hall_range_mv="));
    assert(command("PAIR 0") == ESP_OK);
    assert(memcmp(s_last[tx], start, 8) == 0);
#else
    assert(strstr(s_reply, "requested_hall_range_mv=15"));
    assert(command("PAIR 3290") == ESP_OK);
    const uint8_t custom[8] = {1, 1, 0x34, 0x12, 0xda, 0x0c};
    assert(memcmp(s_last[tx], custom, 8) == 0);
#endif
    assert(memcmp(s_last[rx], start, 8) == 0);
}

static void feed_log(slashvibe_tx_usb_session_t *session, uint16_t seq, uint64_t now)
{
    uint8_t raw[23] = {1, 5, seq, seq >> 8, 13, 0, 0x81, 8, 0, 0, 0};
    memcpy(raw + 11, "[DBG][II", 8);
    uint32_t crc = slashvibe_wire_crc32c(raw, 19);
    for (unsigned i = 0; i < 4; ++i) {
        raw[19 + i] = (uint8_t)(crc >> (8 * i));
    }
    uint8_t wire[25];
    size_t length;
    assert(slashvibe_wire_cobs_encode(raw, sizeof(raw), wire, sizeof(wire) - 1, &length));
    wire[length++] = 0;
    slashvibe_tx_usb_session_feed(session, wire, length, now);
}

static void test_log(slashvibe_tx_usb_session_t *session)
{
    uint8_t wire[16], raw[14], result[13];
    size_t length, decoded;
    assert(slashvibe_tx_usb_session_request_log(session, 100, wire, sizeof(wire), &length));
    assert(slashvibe_wire_cobs_decode(wire, length - 1, raw, sizeof(raw), &decoded));
    assert(decoded == 14 && raw[1] == 5 && !memcmp(raw + 6, "\x01LOG", 4));
    uint16_t seq = session->log_request_sequence;
    feed_log(session, seq + 1, 120);
    assert(!slashvibe_tx_usb_session_take_log(session, result));
    feed_log(session, seq, 140);
    assert(slashvibe_tx_usb_session_take_log(session, result));
    assert(result[1] == 8 && !memcmp(result + 5, "[DBG][II", 8));
    feed_log(session, seq, 160);
    assert(!slashvibe_tx_usb_session_take_log(session, result));
    assert(slashvibe_tx_usb_session_request_log(session, 200, wire, sizeof(wire), &length));
    feed_log(session, session->log_request_sequence, 1000200);
    assert(!slashvibe_tx_usb_session_take_log(session, result));
}

/* Build CRC-valid frames directly to test lengths the encoder refuses to produce. */
static void test_usb_lengths(void)
{
    for (uint16_t n = 0; n <= 33; ++n) {
        const bool control = n >= 1 && n <= 32;
        const bool allowed[] = {false, control, n >= 1 && n <= 13, false, n == 8,
                                n == 4 || n == 13, CONFIG_SLASHVIBE_TX_USB_SHIPPING && n == 4};
        uint8_t raw[10 + 33] = {1, 1, 1, 0, (uint8_t)n, 0, 0xb2};
        uint8_t wire[12 + 33];
        size_t length;
        assert(slashvibe_aw_uart_control_frame_encode(1, raw + 6, n, wire, sizeof(wire),
                                                     &length) == control);
        for (uint8_t ch = 1; ch <= 6; ++ch) {
            raw[1] = ch;
            const uint32_t crc = slashvibe_wire_crc32c(raw, 6u + n);
            for (unsigned i = 0; i < 4; ++i) {
                raw[6 + n + i] = (uint8_t)(crc >> (8 * i));
            }
            assert(slashvibe_wire_cobs_encode(raw, 10u + n, wire, sizeof(wire) - 1, &length));
            wire[length++] = 0;
            slashvibe_aw_uart_parser_t parser;
            slashvibe_aw_uart_parser_init_ac710_usb(&parser);
            slashvibe_aw_uart_parser_feed(&parser, wire, length, NULL, NULL);
            assert(parser.valid_frames == allowed[ch]);
            if (ch == 1) {
                slashvibe_aw_uart_parser_init(&parser);
                slashvibe_aw_uart_parser_feed(&parser, wire, length, NULL, NULL);
                assert(parser.valid_frames == (n == 4));
            }
        }
    }
}

static void test_usb_control(slashvibe_tx_usb_session_t *session)
{
    /* Cover .131 device info, a synthetic UUID, an empty data field and both extension limits. */
    static const struct {
        uint8_t request[32];
        uint16_t request_size;
        uint8_t reply[32];
        uint16_t reply_size;
    } cases[] = {
        {{0x18, 1}, 4, {0x19, 1, 'A', 'C', '7', '1', '0', 'T', 'X', 0, 0x83, 0, 1, 1, 7}, 15},
        {{0x18, 5}, 4, {0x19, 5, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, 18},
        {{0x18, 0xfe}, 4, {0x19, 0xfe}, 2},
        {{0xb2}, 1, {0xb3, [31] = 0xff}, 32},
        {{0xb4, [31] = 0xff}, 32, {0xb5}, 1},
    };
    uint8_t wire[SLASHVIBE_AW_UART_CONTROL_MAX_WIRE];
    size_t length;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        slashvibe_tx_usb_control_frame_t request = {.payload_length = cases[i].request_size};
        memcpy(request.payload, cases[i].request, request.payload_length);
        assert(slashvibe_tx_usb_session_encode_control(session, &request, wire, sizeof(wire),
                                                      &length));
        assert(length == request.payload_length + 12u);
        const uint16_t seq = session->control.sequence;
        assert(slashvibe_aw_uart_control_frame_encode(seq, cases[i].reply, cases[i].reply_size,
                                                      wire, sizeof(wire), &length));
        /* Recover after truncation and CRC errors. Repeated delimiters yield no extra replies. */
        const uint8_t zeros[2] = {0};
        slashvibe_tx_usb_session_feed(session, wire, length / 2, 1);
        slashvibe_tx_usb_session_feed(session, zeros, sizeof(zeros), 2);
        wire[7] ^= 0x40;
        slashvibe_tx_usb_session_feed(session, wire, length, 3);
        wire[7] ^= 0x40;
        const slashvibe_tx_usb_control_frame_t *reply = &session->control.reply;
        for (size_t j = 0; j < length; ++j) {
            assert(!reply->sequence);
            slashvibe_tx_usb_session_feed(session, wire + j, 1, 4);
        }
        assert(reply->sequence == seq && reply->payload_length == cases[i].reply_size);
        assert(!memcmp(reply->payload, cases[i].reply, reply->payload_length));
        session->control.sequence = 0;
        /* Late extended replies must not advance the TX heartbeat sequence. */
        slashvibe_tx_usb_session_feed(session, wire, length, 5);
        assert(!session->rx_wire_sequence_valid);
    }
    assert(session->status.crc_errors == sizeof(cases) / sizeof(cases[0]));
}

static void test_usb_ping(slashvibe_tx_usb_session_t *session)
{
    slashvibe_tx_usb_control_frame_t ping = {.payload = {0x1e, 42, 0xa5, 0x5a}};
    for (uint16_t n = 0; n <= 33; ++n) {
        ping.payload_length = n;
        assert(slashvibe_tx_usb_control_valid(&ping) == (n == 4));
        ping.payload[0] = 0x1f;
        assert(!slashvibe_tx_usb_control_valid(&ping));
        ping.payload[0] = 0x1e;
    }
    ping.payload_length = 4;
    uint8_t wire[4 * SLASHVIBE_AW_UART_MAX_WIRE];
    size_t length;
    assert(slashvibe_tx_usb_session_encode_control(session, &ping, wire, sizeof(wire), &length));
    /* One read contains a short frame, a long frame, a wrong token and the matching PONG. */
    size_t used = 0;
    const uint16_t sizes[] = {3, 5, 4, 4};
    for (unsigned i = 0; i < 4; ++i) {
        const uint8_t pong[5] = {0x1f, i == 2 ? 43 : 42, 0xa5, 0x5a, 0};
        assert(slashvibe_aw_uart_control_frame_encode(10 + i, pong, sizes[i], wire + used,
                                                      sizeof(wire) - used, &length));
        used += length;
    }
    slashvibe_tx_usb_session_feed(session, wire, used, 5);
    assert(session->control.reply.sequence == 13 && session->control.reply.payload_length == 4);
    assert(!session->status.ping_replies && !session->control.guard_token);
    session->control.sequence = 0;
}

static void test_tx_usb(void)
{
    const bool hall = CONFIG_SLASHVIBE_TX_HALL;
    const bool ship = CONFIG_SLASHVIBE_TX_USB_SHIPPING;
    const bool log = CONFIG_SLASHVIBE_TX_USB_LOG_READ;
    slashvibe_tx_usb_session_t session;
    slashvibe_tx_usb_session_init(&session, true);
    slashvibe_tx_usb_session_set_ac710(&session, true);
    session.status.power_ready = true;
    session.status.enumerated = true;
    session.status.protocol_ready = true;
    test_usb_control(&session);
    test_usb_ping(&session);

    uint8_t wire[SLASHVIBE_AW_UART_PAIR_MAX_WIRE];
    size_t size;
    const uint8_t start[8] = {1, 1, 1, 0};
    const uint8_t custom[8] = {1, 1, 1, 0, 15};
    assert(slashvibe_tx_usb_session_encode_pair(&session, start, wire, &size));
    assert(slashvibe_tx_usb_session_encode_pair(&session, custom, wire, &size) == hall);
    test_log(&session);
    assert(slashvibe_tx_usb_session_request_shipping(
        &session, SLASHVIBE_TX_USB_SHIP_ARM, session.log_deadline_us) == ship);
    assert(session.status.shipping.pending == ship);
    assert(session.status.shipping.maintenance_blocked == ship);
    const uint8_t shipping[4] = {1, 1, 0, 0};
    assert(slashvibe_aw_uart_shipping_frame_encode(1, shipping, wire, sizeof(wire), &size) == ship);
    const char *help = slashvibe_command_catalog_help_line();
    assert((strstr(help, "SHIP_ARM") != NULL) == ship);
    assert((strstr(help, "HALL QUERY|START") != NULL) == hall);
    assert((strstr(help, "|LOG") != NULL) == log);
    /* Recognized commands still report driver unavailability without the USB worker. */
    assert(command("LOG") == ESP_ERR_NOT_SUPPORTED);
    assert(strstr(s_reply, "LOG queued=0"));
    assert(command("UNKNOWN") == ESP_ERR_INVALID_ARG);
    assert((strstr(s_reply, "SHIP_ARM") != NULL) == ship);
    /* Keep the LOG prefix in the legacy usage reply that includes the Hall range. */
    assert((strstr(s_reply, "|LOG|PAIR [hall_range_mv=0..3290]") != NULL) == hall);
    assert((strstr(s_reply, "|LOG") != NULL) == (hall || log));
    if (!ship) {
        const char *commands[] = {"SHIP_STATUS", "SHIP_QUERY", "SHIP_ARM", "SHIP_CANCEL"};
        for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
            assert(command(commands[i]) == ESP_ERR_INVALID_ARG);
            assert(strstr(s_reply, "SVDBG:TXUSB usage=") == s_reply);
            assert((strstr(s_reply, "|LOG") != NULL) == (hall || log));
            assert(!strstr(s_reply, "SHIP_"));
            assert((strstr(s_reply, "hall_range") != NULL) == hall);
        }
    } else {
        assert(command("SHIP_STATUS") == ESP_OK);
        assert(strstr(s_reply, "SVDBG:TXUSB SHIP_STATUS pending=0") == s_reply);
        assert(command("SHIP_ARM") == ESP_ERR_NOT_SUPPORTED);
        assert(strstr(s_reply, "SVDBG:TXUSB start=0") == s_reply);
    }
}

int main(void)
{
    test_pair();
    test_usb_lengths();
    test_tx_usb();
    puts("TX USB and wired pairing checks passed");
    return 0;
}
