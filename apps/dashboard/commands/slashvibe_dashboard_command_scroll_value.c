#include "slashvibe_dashboard_command_scroll_value.h"

#include <stddef.h>

#include "slashvibe_command_parse.h"

bool slashvibe_dashboard_command_parse_scroll_value(const char *value,
                                                    slashvibe_dashboard_scroll_value_t *out_value)
{
    if(out_value == NULL) {
        return false;
    }

    if(slashvibe_command_token_equals(value, "UP")) {
        out_value->action = SLASHVIBE_DASHBOARD_SCROLL_BY;
        out_value->delta_y = -160;
        return true;
    }

    if(slashvibe_command_token_equals(value, "DOWN")) {
        out_value->action = SLASHVIBE_DASHBOARD_SCROLL_BY;
        out_value->delta_y = 160;
        return true;
    }

    if(slashvibe_command_token_equals(value, "TOP")) {
        out_value->action = SLASHVIBE_DASHBOARD_SCROLL_TOP;
        out_value->delta_y = 0;
        return true;
    }

    if(slashvibe_command_token_equals(value, "BOTTOM")) {
        out_value->action = SLASHVIBE_DASHBOARD_SCROLL_BOTTOM;
        out_value->delta_y = 0;
        return true;
    }

    int32_t delta = 0;
    if(slashvibe_command_parse_i32(value, &delta)) {
        out_value->action = SLASHVIBE_DASHBOARD_SCROLL_BY;
        out_value->delta_y = delta;
        return true;
    }

    return false;
}
