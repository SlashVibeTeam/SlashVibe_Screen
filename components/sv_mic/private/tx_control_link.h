#pragma once

#include "sv_mic/sv_mic_tx_control.h"
#include "slashvibe_ac710_power.h"

typedef struct {
    sv_ac710_aux_t aux;
    sv_mic_imu_snapshot_t sample;
    uint64_t received_ms, previous_ms;
    uint32_t generation;
    uint32_t sent_ms;
    uint8_t token;
    uint8_t channel;
    uint8_t action;
    uint8_t arg;
    bool sent;
    bool done;
    bool stream_closed;
    sv_mic_tx_reply_t reply;
} sv_mic_tx_link_t;

/* MicControl serializes all calls in one short critical section. The functions
 * never perform I/O, block or retain external pointers. */
void sv_mic_tx_link_reset(sv_mic_tx_link_t *link);
void sv_mic_tx_link_note_ota(sv_mic_tx_link_t *link, uint8_t opcode);
bool sv_mic_tx_link_background_query(sv_mic_tx_link_t *link, uint8_t payload[4]);
bool sv_mic_tx_link_begin(sv_mic_tx_link_t *link, uint8_t action, uint8_t arg, uint32_t generation);
bool sv_mic_tx_link_begin_custom(sv_mic_tx_link_t *link, const sv_ac710_haptic_custom_t *custom,
                                 uint32_t generation);
sv_ac710_aux_step_t sv_mic_tx_link_poll(sv_mic_tx_link_t *link, uint32_t now, uint8_t payload[4]);
/* Short and custom requests share the same owner and cursor. */
sv_ac710_aux_step_t sv_mic_tx_link_poll_request(sv_mic_tx_link_t *link, uint32_t now,
    uint8_t payload[SV_AC710_AUX_HAPTIC_CUSTOM_SIZE], uint16_t *length);
void sv_mic_tx_link_end(sv_mic_tx_link_t *link);
void sv_mic_tx_link_receive(sv_mic_tx_link_t *link, uint8_t channel, const uint8_t *data,
                            size_t size, uint64_t now);
void sv_mic_tx_link_power(sv_mic_tx_link_t *link, const slashvibe_ac710_power_t *power);
sv_mic_imu_snapshot_t sv_mic_imu_snapshot(const sv_mic_tx_link_t *link, uint64_t now);
