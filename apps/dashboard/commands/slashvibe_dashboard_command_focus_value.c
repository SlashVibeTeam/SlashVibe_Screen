#include "slashvibe_dashboard_command_focus_value.h"

#include <stddef.h>

#include "slashvibe_command_parse.h"

bool slashvibe_dashboard_command_parse_focus_value(const char *value,
                                                   slashvibe_dashboard_focus_value_t *out_value)
{
    if(out_value == NULL) {
        return false;
    }

    if(slashvibe_command_token_equals(value, "NEXT")) {
        out_value->action = SLASHVIBE_DASHBOARD_FOCUS_NEXT;
        out_value->index = 0;
        return true;
    }

    if(slashvibe_command_token_equals(value, "PREV") ||
       slashvibe_command_token_equals(value, "PREVIOUS")) {
        out_value->action = SLASHVIBE_DASHBOARD_FOCUS_PREV;
        out_value->index = 0;
        return true;
    }

    int32_t index = 0;
    if(slashvibe_command_parse_i32(value, &index) && index >= 0) {
        out_value->action = SLASHVIBE_DASHBOARD_FOCUS_SET;
        out_value->index = (uint8_t)index;
        return true;
    }

    return false;
}
