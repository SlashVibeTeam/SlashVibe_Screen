#include "slashvibe_ui_command_input.h"

#include <stddef.h>

slashvibe_ui_command_input_t slashvibe_ui_command_input_normalize(const char *arg)
{
    slashvibe_ui_command_input_t input = {
        .command_arg = arg,
        .token_arg = arg,
    };

    if(arg == NULL || *arg == '\0') {
        input.command_arg = "STATUS";
    }

    input.token_arg = input.command_arg;
    while(*input.token_arg == ' ') {
        input.token_arg++;
    }

    return input;
}
