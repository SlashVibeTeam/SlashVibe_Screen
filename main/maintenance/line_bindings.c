#include "maintenance/line_bindings.h"
#include "maintenance/command_bindings.h"
#include <string.h>

bool usb_debug_command_runtime_process_line(const char *line)
{
    if(!line || strncmp(line, "SVDBG:", 6) != 0) return false;
    usb_debug_command_adapter_process_line(line);
    return true;
}
