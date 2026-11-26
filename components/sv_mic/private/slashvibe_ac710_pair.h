#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sv_mic_pair_limits.h"

typedef enum {
    SLASHVIBE_AC710_PEER_RX_UART = 0,
    SLASHVIBE_AC710_PEER_TX_USB = 1,
} slashvibe_ac710_peer_t;
typedef enum {
    SLASHVIBE_AC710_PAIR_IDLE = 0,
    SLASHVIBE_AC710_PAIR_RUNNING,
    SLASHVIBE_AC710_PAIR_COMPLETE,
    SLASHVIBE_AC710_PAIR_ERROR,
} slashvibe_ac710_pair_state_t;
typedef bool (*slashvibe_ac710_pair_send_t)(void *context,
    slashvibe_ac710_peer_t peer, const uint8_t payload[8]);

typedef struct {
    slashvibe_ac710_pair_state_t state;
    uint16_t transaction;
    uint32_t hall_range_mv; /* TX START only; zero retains the default wire form. */
    uint8_t error; /* AC710 reasons: invalid1 busy2 VM3 SDK4 transport5 timeout6 stale7 */
    bool rx_complete;
    bool tx_complete;
    uint8_t rx_status;
    uint8_t tx_status;
    uint32_t send_errors;
    uint32_t invalid_frames;
    uint32_t stale_frames;
    /* Private coordinator state: do not expose pair_code through logs/UI. */
    bool rx_started;
    bool tx_started;
    bool have_pair_code;
    uint32_t pair_code;
    uint32_t started_ms;
    uint32_t polled_ms;
    slashvibe_ac710_pair_send_t send;
    void *context;
} slashvibe_ac710_pair_bridge_t;

/* All calls belong to one bounded worker. send must copy the payload before
 * returning; it must not reenter this coordinator. False is counted and retried. */
void slashvibe_ac710_pair_bridge_init(slashvibe_ac710_pair_bridge_t *bridge,
    slashvibe_ac710_pair_send_t send, void *context);
bool slashvibe_ac710_pair_bridge_start(slashvibe_ac710_pair_bridge_t *bridge,
    uint16_t transaction, uint32_t now_ms);
bool slashvibe_ac710_pair_bridge_start_with_hall_range(slashvibe_ac710_pair_bridge_t *bridge,
    uint16_t transaction, uint32_t now_ms, uint32_t hall_range_mv);
bool slashvibe_ac710_pair_bridge_receive(slashvibe_ac710_pair_bridge_t *bridge,
    slashvibe_ac710_peer_t peer, const uint8_t *payload, size_t length,
    uint32_t now_ms);
void slashvibe_ac710_pair_bridge_tick(slashvibe_ac710_pair_bridge_t *bridge,
    uint32_t now_ms);
void slashvibe_ac710_pair_bridge_transport_down(
    slashvibe_ac710_pair_bridge_t *bridge);
