#include "slashvibe_joystick_mapping.h"

#include <stddef.h>

void sv_joystick_mapping_init(sv_joystick_mapping_t *mapping)
{
    if(mapping == NULL) return;
    mapping->transform = SV_JOYSTICK_TRANSFORM_NORMAL;
}

sv_joystick_transform_t sv_joystick_mapping_transform(
    const sv_joystick_mapping_t *mapping)
{
    if(mapping == NULL || mapping->transform > SV_JOYSTICK_TRANSFORM_MIRROR_HORIZONTAL_ROTATE_LEFT_90)
        return SV_JOYSTICK_TRANSFORM_NORMAL;
    return mapping->transform;
}

void sv_joystick_mapping_canonicalize(sv_joystick_mapping_t *mapping)
{
    if(mapping == NULL) return;
    mapping->transform = sv_joystick_mapping_transform(mapping);
}

sv_joystick_input_t sv_joystick_mapping_apply(const sv_joystick_mapping_t *mapping,
                                              sv_joystick_input_t input)
{
    if(mapping == NULL || input > SV_JOYSTICK_INPUT_LEFT) return input;

    const sv_joystick_transform_t transform = sv_joystick_mapping_transform(mapping);
    uint8_t mapped = (uint8_t)input;
    if(transform >= SV_JOYSTICK_TRANSFORM_MIRROR_HORIZONTAL) {
        /* Horizontal reflection exchanges LEFT and RIGHT. */
        mapped = (uint8_t)((4U - mapped) % 4U);
    }
    return (sv_joystick_input_t)((mapped + ((uint8_t)transform % 4U)) % 4U);
}
