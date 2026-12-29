#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Board-selected adapter for the deployed AC710 RX/TX contract. This does not
 * change the frozen upstream HostLink or screen/TX OTA protocol. */
typedef struct {
    uint8_t kind; /* 2 report, 3 event, 5 voltage, 7 inactivity, 9 error */
    uint8_t sequence; /* Inner sequence may wrap through zero. */
    uint8_t percent;
    uint8_t flags;
    uint16_t voltage_mv;
    uint8_t inactivity_minutes;
    uint8_t inactivity_status;
    uint8_t error;
    bool measurement_valid;
    bool external_power;
    bool charging;
    bool full;
    bool low;
    bool external_weak;
} slashvibe_ac710_power_t;

bool slashvibe_ac710_power_decode(const uint8_t *payload, size_t length,
                                 slashvibe_ac710_power_t *power);
void slashvibe_ac710_power_query(uint8_t sequence, uint8_t payload[4]);

/* Build a channel 3 downlink payload without blocking. Valid wire actions are
 * 0x11, 0x14, 0x16 and 0x18. The sequence may wrap to zero. Only 0x18 accepts
 * minutes. Pass zero for the other actions. The caller owns the buffer, which
 * remains unchanged on failure. */
bool slashvibe_ac710_power_request(uint8_t action, uint8_t seq, uint8_t value, uint8_t payload[4]);

/* The receive task decodes V7 channel 3 feedback inline without blocking or
 * retaining the input. On failure, power remains unchanged. */
bool slashvibe_ac710_power_decode_v7(const uint8_t *payload, size_t length,
                                    slashvibe_ac710_power_t *power);

#ifdef __cplusplus
}
#endif
