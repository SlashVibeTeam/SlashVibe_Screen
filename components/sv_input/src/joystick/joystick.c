#include "sv_joystick.h"

bool sv_joystick_action(const sv_input_event_t *event, slashvibe_action_input_t *input)
{
    if(!event || !input) return false;
    if(event->kind != SV_INPUT_KIND_JOYSTICK ||
       event->element_id != SV_INPUT_ELEMENT_DIRECTION ||
       event->phase != SV_INPUT_PHASE_DIRECTION) {
        return false;
    }

    switch(event->value) {
    case SV_INPUT_JOYSTICK_LEFT:
        *input = SLASHVIBE_ACTION_INPUT_NAVIGATE_LEFT;
        return true;
    case SV_INPUT_JOYSTICK_RIGHT:
        *input = SLASHVIBE_ACTION_INPUT_NAVIGATE_RIGHT;
        return true;
    case SV_INPUT_JOYSTICK_UP:
        *input = SLASHVIBE_ACTION_INPUT_NAVIGATE_UP;
        return true;
    case SV_INPUT_JOYSTICK_DOWN:
        *input = SLASHVIBE_ACTION_INPUT_NAVIGATE_DOWN;
        return true;
    case SV_INPUT_JOYSTICK_CENTER:
        *input = SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP;
        return true;
    default:
        return false;
    }
}
