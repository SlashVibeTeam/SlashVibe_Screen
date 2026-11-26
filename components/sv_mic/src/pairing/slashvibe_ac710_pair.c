#include "slashvibe_ac710_pair.h"
#include <string.h>

static uint16_t u16le(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}
static uint32_t u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void fail(slashvibe_ac710_pair_bridge_t *b, uint8_t reason)
{
    b->state = SLASHVIBE_AC710_PAIR_ERROR;
    b->error = reason;
    b->pair_code = 0u;
    b->have_pair_code = false;
}

static bool expired(slashvibe_ac710_pair_bridge_t *b, uint32_t now)
{
    if ((uint32_t)(now - b->started_ms) < 30000u) return false;
    fail(b, 6u);
    return true;
}

static void send_message(slashvibe_ac710_pair_bridge_t *b,
    slashvibe_ac710_peer_t peer, uint8_t command, uint32_t value)
{
    uint8_t p[8] = {1u, command, (uint8_t)b->transaction,
                   (uint8_t)(b->transaction >> 8), (uint8_t)value,
                   (uint8_t)(value >> 8), (uint8_t)(value >> 16),
                   (uint8_t)(value >> 24)};
    if (!b->send(b->context, peer, p)) b->send_errors++;
}

static void poll(slashvibe_ac710_pair_bridge_t *b)
{
    if (!b->tx_complete)
        send_message(b, SLASHVIBE_AC710_PEER_TX_USB, b->tx_started ? 4u : 1u,
                     b->tx_started ? 0u : b->hall_range_mv);
    if (!b->rx_complete)
        send_message(b, SLASHVIBE_AC710_PEER_RX_UART, b->rx_started ? 4u : 1u, 0u);
    if (b->have_pair_code && b->rx_started && !b->rx_complete)
        send_message(b, SLASHVIBE_AC710_PEER_RX_UART, 2u, b->pair_code);
    if (b->rx_complete && !b->tx_complete)
        send_message(b, SLASHVIBE_AC710_PEER_TX_USB, 3u, 5u);
}

void slashvibe_ac710_pair_bridge_init(slashvibe_ac710_pair_bridge_t *b,
    slashvibe_ac710_pair_send_t send, void *context)
{
    if (b == NULL) return;
    memset(b, 0, sizeof(*b));
    b->send = send;
    b->context = context;
}

bool slashvibe_ac710_pair_bridge_start(slashvibe_ac710_pair_bridge_t *b,
    uint16_t transaction, uint32_t now)
{
    return slashvibe_ac710_pair_bridge_start_with_hall_range(b, transaction, now, 0u);
}

bool slashvibe_ac710_pair_bridge_start_with_hall_range(slashvibe_ac710_pair_bridge_t *b,
    uint16_t transaction, uint32_t now, uint32_t hall_range_mv)
{
    if (b == NULL || b->send == NULL || transaction == 0u ||
        hall_range_mv > SLASHVIBE_AC710_PAIR_HALL_RANGE_MAX_MV ||
        b->state == SLASHVIBE_AC710_PAIR_RUNNING) return false;
    slashvibe_ac710_pair_send_t send = b->send;
    void *context = b->context;
    slashvibe_ac710_pair_bridge_init(b, send, context);
    b->state = SLASHVIBE_AC710_PAIR_RUNNING;
    b->transaction = transaction;
    b->hall_range_mv = hall_range_mv;
    b->started_ms = b->polled_ms = now;
    poll(b);
    return true;
}

bool slashvibe_ac710_pair_bridge_receive(slashvibe_ac710_pair_bridge_t *b,
    slashvibe_ac710_peer_t peer, const uint8_t *p, size_t length, uint32_t now)
{
    if (b == NULL || b->state != SLASHVIBE_AC710_PAIR_RUNNING) return false;
    if (expired(b, now)) return false;
    if (p == NULL || length != 8u || p[0] != 1u ||
        (peer != SLASHVIBE_AC710_PEER_RX_UART && peer != SLASHVIBE_AC710_PEER_TX_USB)) {
        b->invalid_frames++;
        return false;
    }
    if (u16le(p + 2) != b->transaction) {
        b->stale_frames++;
        return false;
    }
    const uint8_t command = p[1];
    const uint32_t value = u32le(p + 4);
    if (command == 2u && peer == SLASHVIBE_AC710_PEER_TX_USB && value != 0u) {
        if (b->have_pair_code && b->pair_code != value) {
            fail(b, 7u);
            return false;
        }
        b->tx_started = true;
        b->have_pair_code = true;
        b->pair_code = value;
        /* A lost RX START must be retried before sending its transaction code;
         * otherwise RX correctly rejects that code as a stale transaction. */
        if (b->rx_started && !b->rx_complete)
            send_message(b, SLASHVIBE_AC710_PEER_RX_UART, 2u, value);
        return true;
    }
    if (command != 4u && !(command == 3u && peer == SLASHVIBE_AC710_PEER_RX_UART)) {
        b->invalid_frames++;
        return false;
    }
    if ((value & UINT32_C(0x80000000)) != 0u) {
        const uint32_t reason = value & UINT32_C(0x7fffffff);
        if (reason < 1u || reason > 7u) { b->invalid_frames++; return false; }
        fail(b, (uint8_t)reason);
        return true;
    }
    if (value < 1u || value > 5u || (command == 3u && value != 5u)) {
        b->invalid_frames++;
        return false;
    }
    if (peer == SLASHVIBE_AC710_PEER_RX_UART) {
        if ((b->rx_complete && value != 5u) || (b->rx_started && value == 1u)) {
            fail(b, 7u);
            return true;
        }
        b->rx_status = (uint8_t)value;
        b->rx_started = value >= 2u;
        if (value == 5u) {
            b->rx_complete = true;
            send_message(b, SLASHVIBE_AC710_PEER_TX_USB, 3u, 5u);
        }
    } else {
        if ((b->tx_complete && value != 5u) || (b->tx_started && value == 1u)) {
            fail(b, 7u);
            return true;
        }
        b->tx_status = (uint8_t)value;
        b->tx_started = value >= 2u;
        if (value == 5u) b->tx_complete = true;
    }
    if (b->rx_complete && b->tx_complete) {
        b->state = SLASHVIBE_AC710_PAIR_COMPLETE;
        b->pair_code = 0u;
        b->have_pair_code = false;
    }
    return true;
}

void slashvibe_ac710_pair_bridge_tick(slashvibe_ac710_pair_bridge_t *b, uint32_t now)
{
    if (b == NULL || b->state != SLASHVIBE_AC710_PAIR_RUNNING || expired(b, now)) return;
    if ((uint32_t)(now - b->polled_ms) >= 300u) {
        b->polled_ms = now;
        poll(b);
    }
}

void slashvibe_ac710_pair_bridge_transport_down(slashvibe_ac710_pair_bridge_t *b)
{
    if (b != NULL && b->state == SLASHVIBE_AC710_PAIR_RUNNING) fail(b, 5u);
}
