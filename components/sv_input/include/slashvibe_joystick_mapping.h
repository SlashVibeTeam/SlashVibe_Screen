#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SV_JOYSTICK_INPUT_UP = 0,
    SV_JOYSTICK_INPUT_RIGHT,
    SV_JOYSTICK_INPUT_DOWN,
    SV_JOYSTICK_INPUT_LEFT,
    SV_JOYSTICK_INPUT_OTHER,
} sv_joystick_input_t;

typedef enum {
    SV_JOYSTICK_TRANSFORM_NORMAL = 0,
    SV_JOYSTICK_TRANSFORM_ROTATE_RIGHT_90,
    SV_JOYSTICK_TRANSFORM_UPSIDE_DOWN,
    SV_JOYSTICK_TRANSFORM_ROTATE_LEFT_90,
    SV_JOYSTICK_TRANSFORM_MIRROR_HORIZONTAL,
    SV_JOYSTICK_TRANSFORM_MIRROR_HORIZONTAL_ROTATE_RIGHT_90,
    SV_JOYSTICK_TRANSFORM_MIRROR_HORIZONTAL_UPSIDE_DOWN,
    SV_JOYSTICK_TRANSFORM_MIRROR_HORIZONTAL_ROTATE_LEFT_90,
} sv_joystick_transform_t;

/* Kept for source compatibility with pre-D4 callers and persisted records. */
typedef enum {
    SV_JOYSTICK_ROTATION_CLOCKWISE = 0,
    SV_JOYSTICK_ROTATION_COUNTERCLOCKWISE,
} sv_joystick_rotation_direction_t;

typedef struct {
    sv_joystick_transform_t transform;
} sv_joystick_mapping_t;

void sv_joystick_mapping_init(sv_joystick_mapping_t *mapping);
sv_joystick_transform_t sv_joystick_mapping_transform(
    const sv_joystick_mapping_t *mapping);
void sv_joystick_mapping_canonicalize(sv_joystick_mapping_t *mapping);
sv_joystick_input_t sv_joystick_mapping_apply(const sv_joystick_mapping_t *mapping,
                                              sv_joystick_input_t input);

#ifdef __cplusplus
}
#endif
