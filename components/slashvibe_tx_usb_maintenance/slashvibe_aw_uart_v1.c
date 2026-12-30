#include "slashvibe_aw_uart_v1.h"

#include <string.h>

#include "slashvibe_wire.h"

#define SV_UART_VERSION 1u
#define SV_UART_HEADER_SIZE 6u
#define SV_UART_CRC_SIZE 4u

_Static_assert(SLASHVIBE_AW_UART_CONTROL_MAX_DECODED < 254u, "CH1 requires short COBS records");
_Static_assert(SLASHVIBE_AW_UART_RX_MAX_DECODED >=
               SV_UART_HEADER_SIZE + SLASHVIBE_AW_UART_OTA_RX_MAX_PAYLOAD + SV_UART_CRC_SIZE,
               "USB receive buffer must fit OTA status");

static uint16_t read_u16_le(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static void write_u16_le(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static void write_u32_le(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

static bool payload_length_is_valid(uint8_t channel,
                                    uint16_t payload_length,
                                    uint16_t ota_max_payload,
                                    bool ac710_usb)
{
    if (ac710_usb && channel == SLASHVIBE_AW_UART_CHANNEL_CONTROL) {
        return payload_length > 0 && payload_length <= SLASHVIBE_AW_UART_CONTROL_MAX_PAYLOAD;
    }
    if (ac710_usb && channel == SLASHVIBE_AW_UART_CHANNEL_POWER) return false;
    if (ac710_usb && channel == SLASHVIBE_AW_UART_CHANNEL_SHIPPING) {
        return SLASHVIBE_TX_USB_SHIPPING_SUPPORTED && payload_length == 4u;
    }
    if (ac710_usb && channel == SLASHVIBE_AW_UART_CHANNEL_DEBUG_LOG)
        return payload_length == 4u || payload_length == 13u;
    if (ac710_usb && channel == SLASHVIBE_AW_UART_CHANNEL_WIRED_PAIR)
        return payload_length == SLASHVIBE_AW_UART_PAIR_PAYLOAD_SIZE;
    if (channel == SLASHVIBE_AW_UART_CHANNEL_CONTROL ||
        channel == SLASHVIBE_AW_UART_CHANNEL_POWER) {
        return payload_length == SLASHVIBE_AW_UART_PAYLOAD_SIZE;
    }
    if (channel == SLASHVIBE_AW_UART_CHANNEL_OTA) {
        return payload_length >= SLASHVIBE_AW_UART_OTA_RX_MIN_PAYLOAD &&
               payload_length <= ota_max_payload;
    }
    return false;
}



static void finish_frame(slashvibe_aw_uart_parser_t *parser,
                         slashvibe_aw_uart_frame_handler_t handler,
                         void *context)
{
    size_t decoded_length = 0u;
    if (parser->discarding || parser->encoded_length == 0u) return;
    if (!slashvibe_wire_cobs_decode(parser->encoded, parser->encoded_length, parser->decoded,
                     sizeof(parser->decoded), &decoded_length) ||
        decoded_length < SV_UART_HEADER_SIZE + SV_UART_CRC_SIZE) {
        parser->frame_errors++;
        return;
    }
    const uint16_t payload_length = read_u16_le(parser->decoded + 4u);
    const size_t expected_length = SV_UART_HEADER_SIZE +
                                   (size_t)payload_length + SV_UART_CRC_SIZE;
    if (parser->decoded[0] != SV_UART_VERSION ||
        read_u16_le(parser->decoded + 2u) == 0u ||
        !payload_length_is_valid(parser->decoded[1], payload_length,
                                 SLASHVIBE_AW_UART_OTA_RX_MAX_PAYLOAD,
                                 parser->ac710_usb) ||
        decoded_length != expected_length) {
        parser->frame_errors++;
        return;
    }
    const uint32_t actual_crc = read_u32_le(parser->decoded +
                                            decoded_length - SV_UART_CRC_SIZE);
    const uint32_t expected_crc = slashvibe_wire_crc32c(
        parser->decoded, decoded_length - SV_UART_CRC_SIZE);
    if (actual_crc != expected_crc) {
        parser->crc_errors++;
        return;
    }
    parser->valid_frames++;
    if (handler != NULL) {
        const slashvibe_aw_uart_frame_t frame = {
            .channel = parser->decoded[1],
            .sequence = read_u16_le(parser->decoded + 2u),
            .payload_length = payload_length,
            .payload = parser->decoded + SV_UART_HEADER_SIZE,
        };
        handler(&frame, context);
    }
}

void slashvibe_aw_uart_parser_init(slashvibe_aw_uart_parser_t *parser)
{
    if (parser != NULL) memset(parser, 0, sizeof(*parser));
}

void slashvibe_aw_uart_parser_init_ac710_usb(slashvibe_aw_uart_parser_t *parser)
{
    slashvibe_aw_uart_parser_init(parser);
    if (parser != NULL) parser->ac710_usb = true;
}

static bool frame_encode_with_scratch(uint8_t channel,
                                      uint16_t sequence,
                                      const uint8_t *payload,
                                      uint16_t payload_length,
                                      uint16_t ota_max_payload,
                                      bool ac710_usb,
                                      uint8_t *decoded,
                                      size_t decoded_capacity,
                                      uint8_t *wire,
                                      size_t wire_capacity,
                                      size_t *wire_length)
{
    if (sequence == 0u ||
        !payload_length_is_valid(channel, payload_length, ota_max_payload,
                                 ac710_usb) ||
        payload == NULL || decoded == NULL || wire == NULL ||
        wire_length == NULL) return false;
    const size_t decoded_length = SV_UART_HEADER_SIZE +
                                  (size_t)payload_length + SV_UART_CRC_SIZE;
    if (decoded_length > decoded_capacity) return false;
    decoded[0] = SV_UART_VERSION;
    decoded[1] = channel;
    write_u16_le(decoded + 2u, sequence);
    write_u16_le(decoded + 4u, payload_length);
    if (payload_length != 0u) {
        memcpy(decoded + SV_UART_HEADER_SIZE, payload, payload_length);
    }
    write_u32_le(decoded + decoded_length - SV_UART_CRC_SIZE,
                 slashvibe_wire_crc32c(
                     decoded, decoded_length - SV_UART_CRC_SIZE));
    size_t encoded_length = 0u;
    if (wire_capacity < 2u ||
        !slashvibe_wire_cobs_encode(decoded, decoded_length, wire, wire_capacity - 1u,
                     &encoded_length) || encoded_length >= wire_capacity) {
        return false;
    }
    wire[encoded_length++] = 0u;
    *wire_length = encoded_length;
    return true;
}

bool slashvibe_aw_uart_frame_encode(uint8_t channel,
                                    uint16_t sequence,
                                    const uint8_t *payload,
                                    uint16_t payload_length,
                                    uint8_t *wire,
                                    size_t wire_capacity,
                                    size_t *wire_length)
{
    uint8_t decoded[SLASHVIBE_AW_UART_RX_MAX_DECODED];
    return frame_encode_with_scratch(
        channel, sequence, payload, payload_length,
        SLASHVIBE_AW_UART_OTA_RX_MAX_PAYLOAD, false, decoded, sizeof(decoded), wire,
        wire_capacity, wire_length);
}

bool slashvibe_aw_uart_frame_encode_ex(uint8_t channel,
                                       uint16_t sequence,
                                       const uint8_t *payload,
                                       uint16_t payload_length,
                                       uint8_t *decoded_scratch,
                                       size_t decoded_capacity,
                                       uint8_t *wire,
                                       size_t wire_capacity,
                                       size_t *wire_length)
{
    return frame_encode_with_scratch(
        channel, sequence, payload, payload_length,
        SLASHVIBE_AW_UART_OTA_TX_MAX_PAYLOAD, false, decoded_scratch,
        decoded_capacity, wire, wire_capacity, wire_length);
}

bool slashvibe_aw_uart_control_frame_encode(uint16_t sequence, const uint8_t *payload,
    uint16_t payload_length, uint8_t *wire, size_t capacity, size_t *length)
{
    uint8_t decoded[SLASHVIBE_AW_UART_CONTROL_MAX_DECODED];
    return frame_encode_with_scratch(SLASHVIBE_AW_UART_CHANNEL_CONTROL, sequence,
        payload, payload_length, SLASHVIBE_AW_UART_OTA_RX_MAX_PAYLOAD, true,
        decoded, sizeof(decoded), wire, capacity, length);
}

bool slashvibe_aw_uart_shipping_frame_encode(uint16_t sequence,
    const uint8_t payload[4], uint8_t *wire, size_t capacity, size_t *length)
{
    uint8_t decoded[14];
    return frame_encode_with_scratch(SLASHVIBE_AW_UART_CHANNEL_SHIPPING,
        sequence, payload, 4u, SLASHVIBE_AW_UART_OTA_RX_MAX_PAYLOAD,
        true, decoded, sizeof(decoded), wire, capacity, length);
}

bool slashvibe_aw_uart_log_read_encode(uint16_t sequence,
    uint8_t *wire, size_t wire_capacity, size_t *wire_length)
{
    const uint8_t payload[4] = {1u, 'L', 'O', 'G'};
    uint8_t decoded[14];
    return frame_encode_with_scratch(SLASHVIBE_AW_UART_CHANNEL_DEBUG_LOG,
        sequence, payload, sizeof(payload),
        SLASHVIBE_AW_UART_OTA_RX_MAX_PAYLOAD, true, decoded, sizeof(decoded),
        wire, wire_capacity, wire_length);
}

bool slashvibe_aw_uart_pair_frame_encode(uint16_t sequence,
    const uint8_t payload[SLASHVIBE_AW_UART_PAIR_PAYLOAD_SIZE],
    uint8_t *wire, size_t wire_capacity, size_t *wire_length)
{
#if !CONFIG_SLASHVIBE_TX_HALL
    /* Reject nonzero START ranges on boards without Hall support. */
    if (payload != NULL && payload[1] == 1u && read_u32_le(payload + 4) != 0u) {
        return false;
    }
#endif
    uint8_t decoded[18];
    return frame_encode_with_scratch(SLASHVIBE_AW_UART_CHANNEL_WIRED_PAIR,
        sequence, payload, SLASHVIBE_AW_UART_PAIR_PAYLOAD_SIZE,
        SLASHVIBE_AW_UART_OTA_RX_MAX_PAYLOAD, true, decoded, sizeof(decoded),
        wire, wire_capacity, wire_length);
}

void slashvibe_aw_uart_parser_feed(slashvibe_aw_uart_parser_t *parser,
                                   const uint8_t *bytes,
                                   size_t length,
                                   slashvibe_aw_uart_frame_handler_t handler,
                                   void *context)
{
    if (parser == NULL || (bytes == NULL && length != 0u)) return;
    for (size_t index = 0u; index < length; ++index) {
        if (bytes[index] == 0u) {
            finish_frame(parser, handler, context);
            parser->encoded_length = 0u;
            parser->discarding = false;
        } else if (!parser->discarding) {
            if (parser->encoded_length >= sizeof(parser->encoded)) {
                parser->encoded_length = 0u;
                parser->discarding = true;
                parser->frame_errors++;
            } else {
                parser->encoded[parser->encoded_length++] = bytes[index];
            }
        }
    }
}
