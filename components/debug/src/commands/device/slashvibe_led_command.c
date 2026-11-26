#include "slashvibe_led_command.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "bsp/board_led.h"

static bool parse_request(const char *arg, uint32_t *request)
{
    *request = 0U;
    if(*arg == '\0') {
        return true;
    }
    if(*arg++ != ' ' || *arg == '\0') {
        return false;
    }
    uint32_t value = 0U;
    for(; *arg != '\0'; ++arg) {
        if(*arg < '0' || *arg > '9') {
            return false;
        }
        const uint32_t digit = (uint32_t)(*arg - '0');
        if(value > (UINT32_MAX - digit) / 10U) {
            return false;
        }
        value = value * 10U + digit;
    }
    if(value == 0U) {
        return false;
    }
    *request = value;
    return true;
}

esp_err_t slashvibe_led_command_run(const char *arg,
                                   const slashvibe_debug_command_io_t *io,
                                   void *user_ctx)
{
    const char *operation = "SET";
    uint32_t request = 0U;
    bool enabled = false;
    bool valid = false;
    if(arg != NULL && strncmp(arg, "STATUS", 6) == 0 &&
       (arg[6] == '\0' || arg[6] == ' ')) {
        operation = "STATUS";
        valid = parse_request(arg + 6, &request);
    } else if(arg != NULL && (arg[0] == '0' || arg[0] == '1') &&
              (arg[1] == '\0' || arg[1] == ' ')) {
        enabled = arg[0] == '1';
        valid = parse_request(arg + 1, &request);
    }

    esp_err_t result = valid ? ESP_OK : ESP_ERR_INVALID_ARG;
    if(valid && strcmp(operation, "SET") == 0) {
        result = board_led_set_enabled(enabled);
    }
    board_led_status_t status;
    const esp_err_t status_result = board_led_get_status(&status);
    if(result == ESP_OK) {
        result = status_result;
        if(result == ESP_OK && strcmp(operation, "SET") == 0 && status.enabled != enabled) {
            result = ESP_FAIL;
        }
    }
    char line[192];
    snprintf(line, sizeof(line),
             "SVDBG:LED op=%s request=%" PRIu32 " result=%s supported=%d enabled=%d gpio=%d active_low=%d",
             operation, request, esp_err_to_name(result), status.supported ? 1 : 0,
             status.enabled ? 1 : 0, status.gpio, status.active_low ? 1 : 0);
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
    return result;
}
