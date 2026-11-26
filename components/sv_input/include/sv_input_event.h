#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    SV_INPUT_CHANGE = 0,
    SV_INPUT_BASELINE = 1,
    SV_INPUT_SOURCE_LOST = 2,
} sv_input_sample_kind_t;

typedef struct {
    sv_input_sample_kind_t kind;
    uint32_t epoch;
    uint32_t time_ms;
    uint8_t keys;
    uint8_t direction;
    uint8_t pressed;
} sv_input_physical_state_t;

typedef enum {
    SV_INPUT_KIND_BUTTON = 1,
    SV_INPUT_KIND_JOYSTICK = 2,
} sv_input_kind_t;

typedef enum {
    SV_INPUT_ELEMENT_KEY1 = 1,
    SV_INPUT_ELEMENT_KEY2 = 2,
    SV_INPUT_ELEMENT_KEY3 = 3,
    SV_INPUT_ELEMENT_DIRECTION = 4,
    SV_INPUT_ELEMENT_KEY4 = 5, /* Independent physical button; never synthesize a center press. */
} sv_input_element_t;

typedef enum {
    SV_INPUT_PHASE_DOWN = 1,
    SV_INPUT_PHASE_UP = 2,
    SV_INPUT_PHASE_DIRECTION = 3,
    SV_INPUT_PHASE_DELTA = 4,
    SV_INPUT_PHASE_HELD = 5,
} sv_input_phase_t;

typedef enum {
    SV_INPUT_JOYSTICK_CENTER = 0,
    SV_INPUT_JOYSTICK_LEFT = 1,
    SV_INPUT_JOYSTICK_RIGHT = 2,
    SV_INPUT_JOYSTICK_UP = 3,
    SV_INPUT_JOYSTICK_DOWN = 4,
} sv_input_direction_t;

typedef enum {
    SV_INPUT_HAS_SOURCE_BOOT_ID = 1u << 0,
    SV_INPUT_HAS_EVENT_TIME = 1u << 1,
    SV_INPUT_HAS_LOST_EVENT_COUNT = 1u << 2,
} sv_input_presence_t;

typedef struct {
    uint8_t source_device_id[16];
    uint64_t source_boot_id;
    uint32_t source_sequence;
    uint32_t connection_epoch;
    uint8_t kind;
    uint8_t element_id;
    uint8_t phase;
    uint8_t presence_flags;
    int32_t value;
    uint32_t duration_ms;
    uint32_t event_time_ms;
    uint16_t lost_event_count;
} sv_input_event_t;

#ifdef __cplusplus
extern "C" {
#endif
bool sv_input_event_is_valid(const sv_input_event_t *event);
#ifdef __cplusplus
}
#endif
