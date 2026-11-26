#pragma once
#include "sv_input_event.h"
#include "slashvibe_action_input.h"
#include "slashvibe_joystick_mapping.h"
#ifdef __cplusplus
extern "C" {
#endif
bool sv_joystick_action(const sv_input_event_t *event, slashvibe_action_input_t *input);
#ifdef __cplusplus
}
#endif
