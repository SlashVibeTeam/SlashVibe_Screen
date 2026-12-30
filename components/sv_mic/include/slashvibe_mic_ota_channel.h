#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* The RX maintenance bridge receives a UART sequence and a 13-byte channel 2 status payload. */
typedef struct {
    uint16_t sequence;
    uint8_t payload[13];
} slashvibe_mic_ota_record_t;

bool slashvibe_mic_ota_claim(void);
bool slashvibe_mic_ota_active(void);
void slashvibe_mic_ota_release(void);
esp_err_t slashvibe_mic_ota_send(uint16_t sequence, const uint8_t *payload,
                                 uint16_t length);
esp_err_t slashvibe_mic_ota_take(slashvibe_mic_ota_record_t *record,
                                 uint32_t timeout_ms);
