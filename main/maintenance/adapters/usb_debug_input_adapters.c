#include "maintenance/adapters/usb_debug_input_adapters.h"
#include <string.h>
#include "slashvibe_debug_command_input.h"
#include "slashvibe_action_input_name.h"
#include "slashvibe_action_input_port.h"
#include "sv_debug_usb.h"
#include <stdio.h>

bool usb_debug_input_action_process(const char *line)
{
    const char *command = slashvibe_debug_command_input_normalize(line);
    if(strncmp(command, "ACTION ", 7) != 0) return false;

    char reply[128];
    const char *name = command + 7;
    if(strcmp(name, "STATUS") == 0) {
        snprintf(reply, sizeof(reply), "SVDBG:ACTION STATUS processed=%lu",
                               (unsigned long)
                               slashvibe_action_input_port_processed_count());
        sv_debug_usb_reply(reply);
        return true;
    }
    slashvibe_action_input_t input;
    esp_err_t result = slashvibe_action_input_from_name(name, &input) ?
        slashvibe_action_input_port_submit(input) : ESP_ERR_INVALID_ARG;
    int n = snprintf(reply, sizeof(reply), "SVDBG:ACTION %s %s", name, esp_err_to_name(result));
    sv_debug_usb_reply(n >= 0 && (size_t)n < sizeof(reply) ? reply : "SVDBG:ERR diagnostic line overflow");
    return true;
}
