#include "sv_buttons.h"

bool sv_buttons_action(const sv_input_event_t *event, slashvibe_action_input_t *input)
{
    if(!event || !input) return false;
    if(event->kind == SV_INPUT_KIND_BUTTON) {
        bool down = event->phase == SV_INPUT_PHASE_DOWN && event->value == 1;
        bool up = event->phase == SV_INPUT_PHASE_UP && event->value == 0;
        if(!down && !up) return false;
        switch(event->element_id) {
        case SV_INPUT_ELEMENT_KEY1:
            *input = down ? SLASHVIBE_ACTION_INPUT_KEY1_DOWN : SLASHVIBE_ACTION_INPUT_KEY1_UP;
            return true;
        case SV_INPUT_ELEMENT_KEY2:
            *input = down ? SLASHVIBE_ACTION_INPUT_KEY2_DOWN : SLASHVIBE_ACTION_INPUT_KEY2_UP;
            return true;
        case SV_INPUT_ELEMENT_KEY3:
            *input = down ? SLASHVIBE_ACTION_INPUT_KEY3_DOWN : SLASHVIBE_ACTION_INPUT_KEY3_UP;
            return true;
        /* KEY4 is a separate physical switch on V6. */
        case SV_INPUT_ELEMENT_KEY4:
            *input = down ? SLASHVIBE_ACTION_INPUT_KEY4_DOWN : SLASHVIBE_ACTION_INPUT_KEY4_UP;
            return true;
        default:
            return false;
        }
    }
    return false;
}
