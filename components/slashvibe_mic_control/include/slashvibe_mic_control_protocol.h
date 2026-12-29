#ifndef SLASHVIBE_MIC_CONTROL_PROTOCOL_H
#define SLASHVIBE_MIC_CONTROL_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SLASHVIBE_MIC_UART_VERSION 1u
#define SLASHVIBE_MIC_UART_CHANNEL_CONTROL 1u
#define SLASHVIBE_MIC_UART_CHANNEL_OTA 2u
#define SLASHVIBE_MIC_UART_CHANNEL_POWER 3u
#define SLASHVIBE_MIC_UART_CHANNEL_WIRED_PAIR 4u
#define SLASHVIBE_MIC_UART_CHANNEL_PAIR SLASHVIBE_MIC_UART_CHANNEL_WIRED_PAIR
#define SLASHVIBE_MIC_UART_CHANNEL_IMU 5u
#define SLASHVIBE_MIC_UART_CHANNEL_HAPTIC 6u
#define SLASHVIBE_MIC_UART_CHANNEL_MAX 6u
#define SLASHVIBE_MIC_UART_HEADER_SIZE 6u
#define SLASHVIBE_MIC_UART_CRC_SIZE 4u
#define SLASHVIBE_MIC_UART_MAX_PAYLOAD 224u
#define SLASHVIBE_MIC_UART_MAX_DECODED_RECORD 234u
#define SLASHVIBE_MIC_UART_MAX_WIRE_RECORD 236u
#define SLASHVIBE_MIC_UART_PARSER_SCRATCH 256u

typedef enum {
    SLASHVIBE_MIC_UART_FRAME_OK = 0,
    SLASHVIBE_MIC_UART_FRAME_COBS_INVALID,
    SLASHVIBE_MIC_UART_FRAME_OVERSIZE,
    SLASHVIBE_MIC_UART_FRAME_TOO_SHORT,
    SLASHVIBE_MIC_UART_FRAME_VERSION_INVALID,
    SLASHVIBE_MIC_UART_FRAME_CHANNEL_INVALID,
    SLASHVIBE_MIC_UART_FRAME_SEQUENCE_INVALID,
    SLASHVIBE_MIC_UART_FRAME_LENGTH_INVALID,
    SLASHVIBE_MIC_UART_FRAME_CRC_MISMATCH,
} slashvibe_mic_uart_frame_result_t;

typedef struct {
    uint8_t channel;
    uint16_t sequence;
    uint16_t payload_length;
    const uint8_t *payload;
} slashvibe_mic_uart_frame_t;

typedef struct {
    uint32_t valid_records;
    uint32_t empty_delimiters;
    uint32_t cobs_errors;
    uint32_t oversize_records;
    uint32_t short_records;
    uint32_t version_errors;
    uint32_t channel_errors;
    uint32_t sequence_errors;
    uint32_t length_errors;
    uint32_t crc_errors;
} slashvibe_mic_uart_protocol_counters_t;

typedef void (*slashvibe_mic_uart_frame_handler_t)(
    const slashvibe_mic_uart_frame_t *frame,
    void *context);

typedef enum {
    SLASHVIBE_MIC_UART_MODE_LEGACY = 0,
    SLASHVIBE_MIC_UART_MODE_AC710,
    SLASHVIBE_MIC_UART_MODE_V7,
} slashvibe_mic_uart_mode_t;

typedef struct {
    uint8_t encoded_record[SLASHVIBE_MIC_UART_PARSER_SCRATCH];
    size_t encoded_length;
    bool discarding_record;
    slashvibe_mic_uart_mode_t mode;
    uint8_t decoded_record[SLASHVIBE_MIC_UART_PARSER_SCRATCH];
    slashvibe_mic_uart_protocol_counters_t counters;
} slashvibe_mic_uart_protocol_t;

void slashvibe_mic_uart_protocol_init(slashvibe_mic_uart_protocol_t *protocol);
void slashvibe_mic_uart_protocol_init_ac710(slashvibe_mic_uart_protocol_t *protocol);
/* Before feeding data, the UART receive task resets the caller's parser and
 * counters without blocking. V7 uplink channel 2 accepts only 13-byte RX OTA
 * status reports. Channel 5 accepts 4-byte replies or 13-byte samples.
 * Frame and payload pointers are valid only during the callback. */
void slashvibe_mic_uart_protocol_init_v7(slashvibe_mic_uart_protocol_t *protocol);
void slashvibe_mic_uart_protocol_feed(
    slashvibe_mic_uart_protocol_t *protocol,
    const uint8_t *bytes,
    size_t length,
    slashvibe_mic_uart_frame_handler_t handler,
    void *context);
size_t slashvibe_mic_uart_protocol_partial_bytes(
    const slashvibe_mic_uart_protocol_t *protocol);
slashvibe_mic_uart_frame_result_t slashvibe_mic_uart_validate_decoded(
    const uint8_t *decoded,
    size_t decoded_length,
    slashvibe_mic_uart_frame_t *frame);
bool slashvibe_mic_uart_encode_frame(
    uint8_t channel,
    uint16_t sequence,
    const uint8_t *payload,
    uint16_t payload_length,
    uint8_t *wire,
    size_t wire_capacity,
    size_t *wire_length);
/* AC710 RX: CONTROL/POWER are exactly 4 B, WIRED_PAIR exactly 8 B;
 * local RX OTA uses channel 2 with 1..197 B payloads. */
bool slashvibe_mic_uart_encode_ac710_frame(
    uint8_t channel, uint16_t sequence, const uint8_t *payload,
    uint16_t payload_length, uint8_t *wire, size_t wire_capacity,
    size_t *wire_length);
/* Encode one P4-to-V7 RX frame without blocking. IMU controls and standard
 * haptic commands use 4 bytes. Channel 6 action 0x34 uses 8 bytes. All haptic
 * replies use 4 bytes. The encoder retains no caller buffers. On failure,
 * discard wire contents and expect wire_length to remain unchanged. */
bool slashvibe_mic_uart_encode_v7_frame(
    uint8_t channel, uint16_t sequence, const uint8_t *payload,
    uint16_t payload_length, uint8_t *wire, size_t wire_capacity,
    size_t *wire_length);
uint16_t slashvibe_mic_uart_sequence_next(uint16_t current);

#ifdef __cplusplus
}
#endif

#endif
