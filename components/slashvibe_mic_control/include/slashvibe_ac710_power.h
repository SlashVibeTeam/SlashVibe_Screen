#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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
