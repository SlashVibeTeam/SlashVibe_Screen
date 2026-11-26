#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_DASHBOARD_COMMAND_REQUEST_DISPATCH = 0,
    SLASHVIBE_DASHBOARD_COMMAND_REQUEST_HELP,
} slashvibe_dashboard_command_request_action_t;

typedef struct {
    slashvibe_dashboard_command_request_action_t action;
    const char *arg;
} slashvibe_dashboard_command_request_t;

bool slashvibe_dashboard_command_parse_request(const char *arg,
                                               slashvibe_dashboard_command_request_t *out_request);

#ifdef __cplusplus
}
#endif
