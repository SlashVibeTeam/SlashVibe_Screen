#include "slashvibe_dashboard_command_dispatch_value.h"

#include <stddef.h>

#include "slashvibe_command_parse.h"

bool slashvibe_dashboard_command_parse_dispatch_value(const char *arg,
                                                      slashvibe_dashboard_dispatch_value_t *out_value)
{
    if(arg == NULL || out_value == NULL) {
        return false;
    }

    if(slashvibe_command_token_equals(arg, "STATUS")) {
        out_value->action = SLASHVIBE_DASHBOARD_DISPATCH_STATUS;
        out_value->value = NULL;
        return true;
    }

    const char *value = NULL;
    if((value = slashvibe_command_prefixed_value(arg, "PAGE ")) != NULL) {
        out_value->action = SLASHVIBE_DASHBOARD_DISPATCH_PAGE;
        out_value->value = value;
        return true;
    }

    if((value = slashvibe_command_prefixed_value(arg, "SCROLL ")) != NULL) {
        out_value->action = SLASHVIBE_DASHBOARD_DISPATCH_SCROLL;
        out_value->value = value;
        return true;
    }

    if((value = slashvibe_command_prefixed_value(arg, "FOCUS ")) != NULL) {
        out_value->action = SLASHVIBE_DASHBOARD_DISPATCH_FOCUS;
        out_value->value = value;
        return true;
    }

    if((value = slashvibe_command_prefixed_value(arg, "DETAIL ")) != NULL) {
        out_value->action = SLASHVIBE_DASHBOARD_DISPATCH_DETAIL;
        out_value->value = value;
        return true;
    }

    if((value = slashvibe_command_prefixed_value(arg, "TASK ")) != NULL) {
        out_value->action = SLASHVIBE_DASHBOARD_DISPATCH_TASK;
        out_value->value = value;
        return true;
    }

    if(slashvibe_command_token_equals(arg, "DEBUG")) {
        out_value->action = SLASHVIBE_DASHBOARD_DISPATCH_DEBUG;
        out_value->value = "STATUS";
        return true;
    }

    if((value = slashvibe_command_prefixed_value(arg, "DEBUG ")) != NULL) {
        out_value->action = SLASHVIBE_DASHBOARD_DISPATCH_DEBUG;
        out_value->value = value;
        return true;
    }

    return false;
}
