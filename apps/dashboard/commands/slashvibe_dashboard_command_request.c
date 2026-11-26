#include "slashvibe_dashboard_command_request.h"

#include <stddef.h>

#include "slashvibe_command_parse.h"

bool slashvibe_dashboard_command_parse_request(const char *arg,
                                               slashvibe_dashboard_command_request_t *out_request)
{
    if(arg == NULL || out_request == NULL) {
        return false;
    }

    out_request->arg = arg;
    if(slashvibe_command_token_equals(arg, "HELP")) {
        out_request->action = SLASHVIBE_DASHBOARD_COMMAND_REQUEST_HELP;
        return true;
    }

    out_request->action = SLASHVIBE_DASHBOARD_COMMAND_REQUEST_DISPATCH;
    return true;
}
