#include "slashvibe_dashboard_command_input.h"

#include <stddef.h>

const char *slashvibe_dashboard_command_input_normalize(const char *arg)
{
    if(arg == NULL || *arg == '\0') {
        arg = "STATUS";
    }
    while(*arg == ' ') {
        arg++;
    }
    return arg;
}
