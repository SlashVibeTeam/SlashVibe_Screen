#ifndef SLASHVIBE_MIC_CONTROL_WIRE_H
#define SLASHVIBE_MIC_CONTROL_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SLASHVIBE_MIC_CONTROL_PAYLOAD_SIZE 4u
#define SLASHVIBE_MIC_CONTROL_VERSION 1u

#define SLASHVIBE_MIC_ACTIVE_KEY1 0x01u
#define SLASHVIBE_MIC_ACTIVE_KEY2 0x02u
#define SLASHVIBE_MIC_ACTIVE_KEY3 0x04u
#define SLASHVIBE_MIC_ACTIVE_JOYSTICK_BUTTON 0x08u
#define SLASHVIBE_MIC_ACTIVE_DIRECTION_SHIFT 4u
#define SLASHVIBE_MIC_ACTIVE_DIRECTION_MASK 0x70u
#define SLASHVIBE_MIC_ACTIVE_RESERVED_MASK 0x80u

typedef enum {
    SLASHVIBE_MIC_PACKET_CONTROL = 1,
    SLASHVIBE_MIC_PACKET_STATUS = 2,
} slashvibe_mic_packet_type_t;

typedef enum {
    SLASHVIBE_MIC_CONTROL_ID_KEY1 = 1,
    SLASHVIBE_MIC_CONTROL_ID_KEY2 = 2,
    SLASHVIBE_MIC_CONTROL_ID_KEY3 = 3,
    SLASHVIBE_MIC_CONTROL_ID_JOYSTICK_DIRECTION = 4,
    SLASHVIBE_MIC_CONTROL_ID_JOYSTICK_BUTTON = 5,
    SLASHVIBE_MIC_CONTROL_ID_ACTIVE_STATE = 6,
} slashvibe_mic_control_id_t;

typedef struct {
    uint8_t type;
    uint8_t wireless_sequence;
    uint8_t id;
    uint8_t value;
} slashvibe_mic_control_packet_t;

typedef enum {
    SLASHVIBE_MIC_CONTROL_PACKET_OK = 0,
    SLASHVIBE_MIC_CONTROL_PACKET_LENGTH_INVALID,
    SLASHVIBE_MIC_CONTROL_PACKET_VERSION_INVALID,
    SLASHVIBE_MIC_CONTROL_PACKET_TYPE_INVALID,
    SLASHVIBE_MIC_CONTROL_PACKET_SEQUENCE_INVALID,
    SLASHVIBE_MIC_CONTROL_PACKET_ID_INVALID,
    SLASHVIBE_MIC_CONTROL_PACKET_VALUE_INVALID,
} slashvibe_mic_control_packet_result_t;

slashvibe_mic_control_packet_result_t slashvibe_mic_control_packet_decode(
    const uint8_t *payload,
    size_t payload_length,
    slashvibe_mic_control_packet_t *packet);

#ifdef __cplusplus
}
#endif

#endif
