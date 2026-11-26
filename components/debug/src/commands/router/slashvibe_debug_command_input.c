#include "slashvibe_debug_command_input.h"

#include <string.h>

const char *slashvibe_debug_command_input_normalize(const char *line)
{
    const char *cmd = line != NULL ? line : "";
    if(strncmp(cmd, "SVDBG:", 6) == 0) {
        cmd += 6;
    }
    return cmd;
}
