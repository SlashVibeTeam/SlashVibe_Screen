#include "slashvibe_mic_control_wire.h"

static bool control_value_is_valid(uint8_t id, uint8_t value)
{
    switch (id) {
    case SLASHVIBE_MIC_CONTROL_ID_KEY1:
    case SLASHVIBE_MIC_CONTROL_ID_KEY2:
    case SLASHVIBE_MIC_CONTROL_ID_KEY3:
    case SLASHVIBE_MIC_CONTROL_ID_JOYSTICK_BUTTON:
        return value <= 1u;
    case SLASHVIBE_MIC_CONTROL_ID_JOYSTICK_DIRECTION:
        return value <= 4u;
    case SLASHVIBE_MIC_CONTROL_ID_ACTIVE_STATE: {
        const uint8_t direction =
            (value & SLASHVIBE_MIC_ACTIVE_DIRECTION_MASK) >>
            SLASHVIBE_MIC_ACTIVE_DIRECTION_SHIFT;
        return (value & SLASHVIBE_MIC_ACTIVE_RESERVED_MASK) == 0u &&
               direction <= 4u;
    }
    default:
        return false;
    }
}

slashvibe_mic_control_packet_result_t slashvibe_mic_control_packet_decode(
    const uint8_t *payload,
    size_t payload_length,
    slashvibe_mic_control_packet_t *packet)
{
    if (payload == NULL || packet == NULL ||
        payload_length != SLASHVIBE_MIC_CONTROL_PAYLOAD_SIZE) {
        return SLASHVIBE_MIC_CONTROL_PACKET_LENGTH_INVALID;
    }
    if ((payload[0] >> 4) != SLASHVIBE_MIC_CONTROL_VERSION) {
        return SLASHVIBE_MIC_CONTROL_PACKET_VERSION_INVALID;
    }
    const uint8_t type = payload[0] & 0x0Fu;
    if (type != SLASHVIBE_MIC_PACKET_CONTROL &&
        type != SLASHVIBE_MIC_PACKET_STATUS) {
        return SLASHVIBE_MIC_CONTROL_PACKET_TYPE_INVALID;
    }
    if (payload[1] == 0u) {
        return SLASHVIBE_MIC_CONTROL_PACKET_SEQUENCE_INVALID;
    }
    if (type == SLASHVIBE_MIC_PACKET_CONTROL) {
        if (payload[2] < SLASHVIBE_MIC_CONTROL_ID_KEY1 ||
            payload[2] > SLASHVIBE_MIC_CONTROL_ID_ACTIVE_STATE) {
            return SLASHVIBE_MIC_CONTROL_PACKET_ID_INVALID;
        }
        if (!control_value_is_valid(payload[2], payload[3])) {
            return SLASHVIBE_MIC_CONTROL_PACKET_VALUE_INVALID;
        }
    } else if (payload[2] < 1u || payload[2] > 2u) {
        return SLASHVIBE_MIC_CONTROL_PACKET_ID_INVALID;
    }
    *packet = (slashvibe_mic_control_packet_t){
        .type = type,
        .wireless_sequence = payload[1],
        .id = payload[2],
        .value = payload[3],
    };
    return SLASHVIBE_MIC_CONTROL_PACKET_OK;
}
