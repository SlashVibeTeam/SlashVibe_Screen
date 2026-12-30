#ifndef SLASHVIBE_AW_UART_V1_H
#define SLASHVIBE_AW_UART_V1_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

/* Gate both encoding and decoding of shipping channel 6 on the same capability. */
#if CONFIG_SLASHVIBE_TX_USB_SHIPPING
#define SLASHVIBE_TX_USB_SHIPPING_SUPPORTED 1
#else
#define SLASHVIBE_TX_USB_SHIPPING_SUPPORTED 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Legacy AW control and AC710 PING/PONG payloads remain four bytes long. */
#define SLASHVIBE_AW_UART_PAYLOAD_SIZE 4u
#define SLASHVIBE_AW_UART_MAX_PAYLOAD SLASHVIBE_AW_UART_PAYLOAD_SIZE
#define SLASHVIBE_AW_UART_MAX_DECODED 14u
#define SLASHVIBE_AW_UART_MAX_WIRE 16u

/* AC710 USB channel 1 adds a 6-byte header, 4-byte CRC32C and 2 bytes for COBS and framing. */
#define SLASHVIBE_AW_UART_CONTROL_MAX_PAYLOAD 32u
#define SLASHVIBE_AW_UART_CONTROL_MAX_DECODED (SLASHVIBE_AW_UART_CONTROL_MAX_PAYLOAD + 10u)
#define SLASHVIBE_AW_UART_CONTROL_MAX_WIRE (SLASHVIBE_AW_UART_CONTROL_MAX_DECODED + 2u)

/* USB maintenance channel 2 is asymmetric: P4 sends OTA chunks up to 197
 * bytes and receives only the compact 13-byte TX status packet. */
#define SLASHVIBE_AW_UART_OTA_RX_MIN_PAYLOAD 1u
#define SLASHVIBE_AW_UART_OTA_RX_MAX_PAYLOAD 13u
#define SLASHVIBE_AW_UART_OTA_TX_MAX_PAYLOAD 197u
#define SLASHVIBE_AW_UART_RX_MAX_DECODED SLASHVIBE_AW_UART_CONTROL_MAX_DECODED
#define SLASHVIBE_AW_UART_RX_MAX_WIRE SLASHVIBE_AW_UART_CONTROL_MAX_WIRE
#define SLASHVIBE_AW_UART_TX_MAX_DECODED 207u
#define SLASHVIBE_AW_UART_TX_MAX_WIRE 209u

#define SLASHVIBE_AW_UART_CHANNEL_CONTROL 1u
#define SLASHVIBE_AW_UART_CHANNEL_OTA      2u
#define SLASHVIBE_AW_UART_CHANNEL_RESERVED SLASHVIBE_AW_UART_CHANNEL_OTA
#define SLASHVIBE_AW_UART_CHANNEL_POWER   3u
#define SLASHVIBE_AW_UART_CHANNEL_WIRED_PAIR 4u
#define SLASHVIBE_AW_UART_CHANNEL_DEBUG_LOG 5u
#define SLASHVIBE_AW_UART_CHANNEL_SHIPPING 6u
#define SLASHVIBE_AW_UART_PAIR_PAYLOAD_SIZE 8u
#define SLASHVIBE_AW_UART_PAIR_MAX_WIRE 20u

typedef struct {
    uint8_t channel;
    uint16_t sequence;
    uint16_t payload_length;
    const uint8_t *payload;
} slashvibe_aw_uart_frame_t;

typedef void (*slashvibe_aw_uart_frame_handler_t)(
    const slashvibe_aw_uart_frame_t *frame,
    void *context);

typedef struct {
    uint8_t encoded[SLASHVIBE_AW_UART_RX_MAX_WIRE];
    uint8_t decoded[SLASHVIBE_AW_UART_RX_MAX_DECODED];
    size_t encoded_length;
    bool discarding;
    bool ac710_usb;
    uint32_t valid_frames;
    uint32_t frame_errors;
    uint32_t crc_errors;
} slashvibe_aw_uart_parser_t;

void slashvibe_aw_uart_parser_init(slashvibe_aw_uart_parser_t *parser);
/* Explicit AC710 USB profile: channels 1/2/4 and bounded debug log 5. */
void slashvibe_aw_uart_parser_init_ac710_usb(slashvibe_aw_uart_parser_t *parser);
/* Encode one AC710 USB channel 1 frame into caller storage. Only success sets length.
 * The session checks the handshake and direction. The codec leaves the opcode opaque. */
bool slashvibe_aw_uart_control_frame_encode(uint16_t sequence, const uint8_t *payload,
    uint16_t payload_length, uint8_t *wire, size_t capacity, size_t *length);
bool slashvibe_aw_uart_log_read_encode(uint16_t sequence,
    uint8_t *wire, size_t wire_capacity, size_t *wire_length);
bool slashvibe_aw_uart_shipping_frame_encode(uint16_t sequence,
    const uint8_t payload[4], uint8_t *wire, size_t capacity, size_t *length);
bool slashvibe_aw_uart_pair_frame_encode(uint16_t sequence,
    const uint8_t payload[SLASHVIBE_AW_UART_PAIR_PAYLOAD_SIZE],
    uint8_t *wire, size_t wire_capacity, size_t *wire_length);
bool slashvibe_aw_uart_frame_encode(uint8_t channel,
                                    uint16_t sequence,
                                    const uint8_t *payload,
                                    uint16_t payload_length,
                                    uint8_t *wire,
                                    size_t wire_capacity,
                                    size_t *wire_length);
bool slashvibe_aw_uart_frame_encode_ex(uint8_t channel,
                                       uint16_t sequence,
                                       const uint8_t *payload,
                                       uint16_t payload_length,
                                       uint8_t *decoded_scratch,
                                       size_t decoded_capacity,
                                       uint8_t *wire,
                                       size_t wire_capacity,
                                       size_t *wire_length);
void slashvibe_aw_uart_parser_feed(slashvibe_aw_uart_parser_t *parser,
                                   const uint8_t *bytes,
                                   size_t length,
                                   slashvibe_aw_uart_frame_handler_t handler,
                                   void *context);

#ifdef __cplusplus
}
#endif

#endif
