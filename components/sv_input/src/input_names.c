#include "slashvibe_action_input_name.h"

#include <string.h>

bool slashvibe_action_input_from_name(const char *name,
                                      slashvibe_action_input_t *out_input)
{
    if(name == NULL || out_input == NULL) return false;
    static const struct {
        const char *name;
        slashvibe_action_input_t input;
    } values[] = {
        {"LEFT", SLASHVIBE_ACTION_INPUT_NAVIGATE_LEFT},
        {"RIGHT", SLASHVIBE_ACTION_INPUT_NAVIGATE_RIGHT},
        {"UP", SLASHVIBE_ACTION_INPUT_NAVIGATE_UP},
        {"DOWN", SLASHVIBE_ACTION_INPUT_NAVIGATE_DOWN},
        {"ENTER", SLASHVIBE_ACTION_INPUT_ACTIVATE},
        {"STOP", SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP},
    };
    for(size_t index = 0; index < sizeof(values) / sizeof(values[0]); ++index) {
        if(strcmp(name, values[index].name) == 0) {
            *out_input = values[index].input;
            return true;
        }
    }
    return false;
}
