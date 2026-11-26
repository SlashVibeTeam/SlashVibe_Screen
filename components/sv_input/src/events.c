#include "sv_input_event.h"

bool sv_input_event_is_valid(
    const sv_input_event_t *event)
{
    if (event == NULL || event->connection_epoch == 0u ||
        event->source_sequence == 0u ||
        (event->presence_flags & ~UINT8_C(0x07)) != 0u) return false;

    bool has_source_id = false;
    for (size_t index = 0u; index < sizeof(event->source_device_id); ++index) {
        has_source_id = has_source_id || event->source_device_id[index] != 0u;
    }
    const bool has_source_boot_id =
        (event->presence_flags & SV_INPUT_HAS_SOURCE_BOOT_ID) != 0u;
    const bool has_event_time =
        (event->presence_flags & SV_INPUT_HAS_EVENT_TIME) != 0u;
    const bool has_lost_event_count =
        (event->presence_flags & SV_INPUT_HAS_LOST_EVENT_COUNT) != 0u;
    if (!has_source_id ||
        (has_source_boot_id && event->source_boot_id == 0u) ||
        (!has_source_boot_id && event->source_boot_id != 0u) ||
        (!has_event_time && event->event_time_ms != 0u) ||
        (!has_lost_event_count && event->lost_event_count != 0u)) return false;

    if (event->kind == SV_INPUT_KIND_BUTTON) {
        const bool valid_element =
            event->element_id == SV_INPUT_ELEMENT_KEY1 ||
            event->element_id == SV_INPUT_ELEMENT_KEY2 ||
            event->element_id == SV_INPUT_ELEMENT_KEY3 ||
            event->element_id == SV_INPUT_ELEMENT_KEY4;
        if (!valid_element) return false;
        if (event->phase == SV_INPUT_PHASE_DOWN) {
            return event->value == 1 && event->duration_ms == 0u;
        }
        if (event->phase == SV_INPUT_PHASE_UP) {
            return event->value == 0;
        }
        if (event->phase == SV_INPUT_PHASE_HELD) {
            return event->value == 1;
        }
        return false;
    }
    return event->kind == SV_INPUT_KIND_JOYSTICK &&
           event->element_id == SV_INPUT_ELEMENT_DIRECTION &&
           event->phase == SV_INPUT_PHASE_DIRECTION &&
           event->value >= SV_INPUT_JOYSTICK_CENTER &&
           event->value <= SV_INPUT_JOYSTICK_DOWN &&
           event->duration_ms == 0u;
}

#include "sv_buttons.h"
#include "sv_joystick.h"

bool sv_input_event_action(const sv_input_event_t *event, slashvibe_action_input_t *input)
{
    return sv_buttons_action(event, input) || sv_joystick_action(event, input);
}
