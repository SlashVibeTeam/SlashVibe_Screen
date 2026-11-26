#include "slashvibe_dashboard_command_detail_value.h"

#include <stddef.h>

#include "slashvibe_command_parse.h"

bool slashvibe_dashboard_command_parse_detail_value(const char *value,
                                                    slashvibe_dashboard_detail_action_t *out_action)
{
    if(out_action == NULL) {
        return false;
    }

    if(slashvibe_command_token_equals(value, "OPEN")) {
        *out_action = SLASHVIBE_DASHBOARD_DETAIL_OPEN;
        return true;
    }

    if(slashvibe_command_token_equals(value, "CLOSE")) {
        *out_action = SLASHVIBE_DASHBOARD_DETAIL_CLOSE;
        return true;
    }

    return false;
}
