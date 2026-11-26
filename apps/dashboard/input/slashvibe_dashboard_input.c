#include "slashvibe_dashboard_input.h"

#include "lvgl.h"

static sv_joystick_input_t input_from_key(uint32_t key)
{
    switch(key) {
    case LV_KEY_UP: return SV_JOYSTICK_INPUT_UP;
    case LV_KEY_RIGHT: return SV_JOYSTICK_INPUT_RIGHT;
    case LV_KEY_DOWN: return SV_JOYSTICK_INPUT_DOWN;
    case LV_KEY_LEFT: return SV_JOYSTICK_INPUT_LEFT;
    default: return SV_JOYSTICK_INPUT_OTHER;
    }
}

static uint32_t key_from_input(sv_joystick_input_t input,
                               uint32_t fallback)
{
    switch(input) {
    case SV_JOYSTICK_INPUT_UP: return LV_KEY_UP;
    case SV_JOYSTICK_INPUT_RIGHT: return LV_KEY_RIGHT;
    case SV_JOYSTICK_INPUT_DOWN: return LV_KEY_DOWN;
    case SV_JOYSTICK_INPUT_LEFT: return LV_KEY_LEFT;
    case SV_JOYSTICK_INPUT_OTHER:
    default: return fallback;
    }
}

uint32_t sv_dashboard_input_map_key(const sv_joystick_mapping_t *mapping,
                                    uint32_t physical_key)
{
    return key_from_input(
        sv_joystick_mapping_apply(mapping, input_from_key(physical_key)),
        physical_key);
}
