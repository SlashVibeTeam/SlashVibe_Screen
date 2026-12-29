#pragma once

#include "sv_ac710_aux.h"
#include "sv_mic_device.h"

/* Wire action IDs. P4 chooses the channel, UART payload and transaction ID. */
enum {
    SV_MIC_V7_BATTERY = 0x11,
    SV_MIC_V7_VOLTAGE = 0x14,
    SV_MIC_V7_INACTIVITY_GET = 0x16,
    SV_MIC_V7_INACTIVITY_SET = 0x18,
    SV_MIC_V7_PING = 0x1e,
};

typedef struct {
    uint16_t transaction;
    uint16_t value; /* Battery percent, voltage in mV, minutes, AUX result or cursor. */
    uint8_t flags;  /* Raw TX flags for a solicited battery report. */
    uint8_t error;  /* Success 0, power 1..3, AUX 0x80..0x84, haptics disabled 0x85. */
} sv_mic_v7_reply_t;

typedef struct {
    sv_mic_sample_t stamp;
    sv_ac710_imu_sample_t axes;
    uint32_t received;
    uint32_t gaps;
    bool streaming;
    uint32_t stream_generation; /* Only the CDC session that opened the stream receives events. */
    /* Only a consecutive predecessor can be forwarded. It shares gaps and
     * has received - 1 (modulo 2^32). Queries always use the newest axes. */
    uint32_t series, source;
    uint32_t uart_single, uart_double, uart_burst, uart_max_bytes, uart_max_us;
    sv_ac710_imu_sample_t previous;
    uint32_t previous_age_ms;
    bool has_previous;
} sv_mic_imu_snapshot_t;
