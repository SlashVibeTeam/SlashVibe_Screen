#include "slashvibe_mic_control_protocol.h"
#include "sv_ac710_aux.h"
#include "slashvibe_wire.h"

#include <string.h>

static uint16_t read_u16_le(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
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


uint16_t slashvibe_mic_uart_sequence_next(uint16_t current)
{
    current++;
    return current == 0u ? 1u : current;
}

static bool channel_valid(uint8_t channel, slashvibe_mic_uart_mode_t mode)
{
    if (channel < SLASHVIBE_MIC_UART_CHANNEL_CONTROL) {
        return false;
    }
    switch (mode) {
    case SLASHVIBE_MIC_UART_MODE_LEGACY:
        return channel <= SLASHVIBE_MIC_UART_CHANNEL_OTA;
    case SLASHVIBE_MIC_UART_MODE_AC710:
        return channel <= SLASHVIBE_MIC_UART_CHANNEL_WIRED_PAIR;
    case SLASHVIBE_MIC_UART_MODE_V7:
        return channel <= SLASHVIBE_MIC_UART_CHANNEL_MAX;
    default:
        return false;
    }
}

static bool payload_valid(uint8_t channel, uint16_t length, slashvibe_mic_uart_mode_t mode,
                          const uint8_t *request)
{
    if (mode == SLASHVIBE_MIC_UART_MODE_LEGACY) {
        return length <= SLASHVIBE_MIC_UART_MAX_PAYLOAD;
    }
    if (mode == SLASHVIBE_MIC_UART_MODE_V7 && channel == SLASHVIBE_MIC_UART_CHANNEL_HAPTIC) {
        /* Only a downlink PLAY_CUSTOM has an extended body. Replies stay short. */
        const bool custom = request && length && request[0] == SV_AC710_AUX_HAPTIC_PLAY_CUSTOM;
        return length == (custom ? SV_AC710_AUX_HAPTIC_CUSTOM_SIZE : SV_AC710_AUX_CONTROL_SIZE);
    }
    if (mode == SLASHVIBE_MIC_UART_MODE_V7 && !request) {
        if (channel == SLASHVIBE_MIC_UART_CHANNEL_OTA) {
            return length == 13u;
        }
        if (channel == SLASHVIBE_MIC_UART_CHANNEL_IMU) {
            return length == 4u || length == 13u;
        }
    }
    if (channel == SLASHVIBE_MIC_UART_CHANNEL_OTA) {
        return length >= 1u && length <= 197u;
    }
    return length == (channel == SLASHVIBE_MIC_UART_CHANNEL_WIRED_PAIR ? 8u : 4u);
}

static bool encode_frame(
    uint8_t channel,
    uint16_t sequence,
    const uint8_t *payload,
    uint16_t payload_length,
    uint8_t *wire,
    size_t wire_capacity,
    size_t *wire_length,
    slashvibe_mic_uart_mode_t mode)
{
    if (!channel_valid(channel, mode) ||
        sequence == 0u || (payload_length != 0u && payload == NULL) ||
        !payload_valid(channel, payload_length, mode, payload) || wire == NULL ||
        wire_length == NULL || wire_capacity < 2u) {
        return false;
    }

    uint8_t decoded[SLASHVIBE_MIC_UART_MAX_DECODED_RECORD];
    const size_t decoded_length = SLASHVIBE_MIC_UART_HEADER_SIZE +
                                  payload_length + SLASHVIBE_MIC_UART_CRC_SIZE;
    decoded[0] = SLASHVIBE_MIC_UART_VERSION;
    decoded[1] = channel;
    write_u16_le(decoded + 2u, sequence);
    write_u16_le(decoded + 4u, payload_length);
    if (payload_length != 0u) {
        memcpy(decoded + SLASHVIBE_MIC_UART_HEADER_SIZE, payload, payload_length);
    }
    write_u32_le(decoded + decoded_length - SLASHVIBE_MIC_UART_CRC_SIZE,
                 slashvibe_wire_crc32c(
                     decoded, decoded_length - SLASHVIBE_MIC_UART_CRC_SIZE));

    size_t encoded_length = 0u;
    if (!slashvibe_wire_cobs_encode(decoded, decoded_length, wire, wire_capacity - 1u,
                     &encoded_length)) return false;
    wire[encoded_length++] = 0u;
    *wire_length = encoded_length;
    return true;
}

bool slashvibe_mic_uart_encode_frame(
    uint8_t channel, uint16_t sequence, const uint8_t *payload,
    uint16_t payload_length, uint8_t *wire, size_t wire_capacity,
    size_t *wire_length)
{
    return encode_frame(channel, sequence, payload, payload_length, wire,
                        wire_capacity, wire_length, SLASHVIBE_MIC_UART_MODE_LEGACY);
}

bool slashvibe_mic_uart_encode_ac710_frame(
    uint8_t channel, uint16_t sequence, const uint8_t *payload,
    uint16_t payload_length, uint8_t *wire, size_t wire_capacity,
    size_t *wire_length)
{
    return encode_frame(channel, sequence, payload, payload_length, wire,
                        wire_capacity, wire_length, SLASHVIBE_MIC_UART_MODE_AC710);
}

bool slashvibe_mic_uart_encode_v7_frame(
    uint8_t channel, uint16_t sequence, const uint8_t *payload,
    uint16_t payload_length, uint8_t *wire, size_t wire_capacity,
    size_t *wire_length)
{
    return encode_frame(channel, sequence, payload, payload_length, wire,
                        wire_capacity, wire_length, SLASHVIBE_MIC_UART_MODE_V7);
}

static slashvibe_mic_uart_frame_result_t validate_decoded(
    const uint8_t *decoded,
    size_t decoded_length,
    slashvibe_mic_uart_frame_t *frame,
    slashvibe_mic_uart_mode_t mode)
{
    if (decoded == NULL || frame == NULL) {
        return SLASHVIBE_MIC_UART_FRAME_TOO_SHORT;
    }
    if (decoded_length > SLASHVIBE_MIC_UART_MAX_DECODED_RECORD) {
        return SLASHVIBE_MIC_UART_FRAME_OVERSIZE;
    }
    if (decoded_length < SLASHVIBE_MIC_UART_HEADER_SIZE +
                         SLASHVIBE_MIC_UART_CRC_SIZE) {
        return SLASHVIBE_MIC_UART_FRAME_TOO_SHORT;
    }
    if (decoded[0] != SLASHVIBE_MIC_UART_VERSION) {
        return SLASHVIBE_MIC_UART_FRAME_VERSION_INVALID;
    }
    if (!channel_valid(decoded[1], mode)) {
        return SLASHVIBE_MIC_UART_FRAME_CHANNEL_INVALID;
    }
    const uint16_t sequence = read_u16_le(decoded + 2u);
    if (sequence == 0u) return SLASHVIBE_MIC_UART_FRAME_SEQUENCE_INVALID;
    const uint16_t payload_length = read_u16_le(decoded + 4u);
    const size_t expected_length = SLASHVIBE_MIC_UART_HEADER_SIZE +
                                   payload_length + SLASHVIBE_MIC_UART_CRC_SIZE;
    if (!payload_valid(decoded[1], payload_length, mode, NULL) ||
        decoded_length != expected_length) {
        return SLASHVIBE_MIC_UART_FRAME_LENGTH_INVALID;
    }
    const uint32_t expected_crc =
        read_u32_le(decoded + decoded_length - SLASHVIBE_MIC_UART_CRC_SIZE);
    if (expected_crc != slashvibe_wire_crc32c(
                            decoded,
                            decoded_length - SLASHVIBE_MIC_UART_CRC_SIZE)) {
        return SLASHVIBE_MIC_UART_FRAME_CRC_MISMATCH;
    }
    *frame = (slashvibe_mic_uart_frame_t){
        .channel = decoded[1],
        .sequence = sequence,
        .payload_length = payload_length,
        .payload = payload_length == 0u ? NULL :
                   decoded + SLASHVIBE_MIC_UART_HEADER_SIZE,
    };
    return SLASHVIBE_MIC_UART_FRAME_OK;
}

void slashvibe_mic_uart_protocol_init(slashvibe_mic_uart_protocol_t *protocol)
{
    if (protocol != NULL) memset(protocol, 0, sizeof(*protocol));
}

slashvibe_mic_uart_frame_result_t slashvibe_mic_uart_validate_decoded(
    const uint8_t *decoded, size_t decoded_length,
    slashvibe_mic_uart_frame_t *frame)
{
    return validate_decoded(decoded, decoded_length, frame, SLASHVIBE_MIC_UART_MODE_LEGACY);
}

void slashvibe_mic_uart_protocol_init_ac710(slashvibe_mic_uart_protocol_t *protocol)
{
    slashvibe_mic_uart_protocol_init(protocol);
    if (protocol != NULL) {
        protocol->mode = SLASHVIBE_MIC_UART_MODE_AC710;
    }
}

void slashvibe_mic_uart_protocol_init_v7(slashvibe_mic_uart_protocol_t *protocol)
{
    slashvibe_mic_uart_protocol_init(protocol);
    if (protocol != NULL) {
        protocol->mode = SLASHVIBE_MIC_UART_MODE_V7;
    }
}

static void count_result(slashvibe_mic_uart_protocol_t *protocol,
                         slashvibe_mic_uart_frame_result_t result)
{
    switch (result) {
    case SLASHVIBE_MIC_UART_FRAME_COBS_INVALID:
        protocol->counters.cobs_errors++;
        break;
    case SLASHVIBE_MIC_UART_FRAME_OVERSIZE:
        protocol->counters.oversize_records++;
        break;
    case SLASHVIBE_MIC_UART_FRAME_TOO_SHORT:
        protocol->counters.short_records++;
        break;
    case SLASHVIBE_MIC_UART_FRAME_VERSION_INVALID:
        protocol->counters.version_errors++;
        break;
    case SLASHVIBE_MIC_UART_FRAME_CHANNEL_INVALID:
        protocol->counters.channel_errors++;
        break;
    case SLASHVIBE_MIC_UART_FRAME_SEQUENCE_INVALID:
        protocol->counters.sequence_errors++;
        break;
    case SLASHVIBE_MIC_UART_FRAME_LENGTH_INVALID:
        protocol->counters.length_errors++;
        break;
    case SLASHVIBE_MIC_UART_FRAME_CRC_MISMATCH:
        protocol->counters.crc_errors++;
        break;
    case SLASHVIBE_MIC_UART_FRAME_OK:
    default:
        break;
    }
}

static void parse_record(slashvibe_mic_uart_protocol_t *protocol,
                         slashvibe_mic_uart_frame_handler_t handler,
                         void *context)
{
    size_t decoded_length = 0u;
    if (!slashvibe_wire_cobs_decode(protocol->encoded_record, protocol->encoded_length,
                     protocol->decoded_record, sizeof(protocol->decoded_record),
                     &decoded_length)) {
        count_result(protocol, SLASHVIBE_MIC_UART_FRAME_COBS_INVALID);
        return;
    }
    slashvibe_mic_uart_frame_t frame;
    const slashvibe_mic_uart_frame_result_t result =
        validate_decoded(protocol->decoded_record, decoded_length, &frame,
                         protocol->mode);
    if (result != SLASHVIBE_MIC_UART_FRAME_OK) {
        count_result(protocol, result);
        return;
    }
    protocol->counters.valid_records++;
    if (handler != NULL) handler(&frame, context);
}

void slashvibe_mic_uart_protocol_feed(
    slashvibe_mic_uart_protocol_t *protocol,
    const uint8_t *bytes,
    size_t length,
    slashvibe_mic_uart_frame_handler_t handler,
    void *context)
{
    if (protocol == NULL || (bytes == NULL && length != 0u)) return;
    for (size_t index = 0u; index < length; ++index) {
        if (bytes[index] == 0u) {
            if (protocol->discarding_record) {
                protocol->discarding_record = false;
            } else if (protocol->encoded_length == 0u) {
                protocol->counters.empty_delimiters++;
            } else {
                parse_record(protocol, handler, context);
            }
            protocol->encoded_length = 0u;
            continue;
        }
        if (protocol->discarding_record) continue;
        if (protocol->encoded_length >= SLASHVIBE_MIC_UART_MAX_WIRE_RECORD - 1u) {
            protocol->encoded_length = 0u;
            protocol->discarding_record = true;
            protocol->counters.oversize_records++;
            continue;
        }
        protocol->encoded_record[protocol->encoded_length++] = bytes[index];
    }
}

size_t slashvibe_mic_uart_protocol_partial_bytes(
    const slashvibe_mic_uart_protocol_t *protocol)
{
    return protocol == NULL ? 0u : protocol->encoded_length;
}
