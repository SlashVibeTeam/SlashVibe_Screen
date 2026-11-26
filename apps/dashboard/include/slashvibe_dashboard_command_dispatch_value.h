#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_DASHBOARD_DISPATCH_STATUS = 0,
    SLASHVIBE_DASHBOARD_DISPATCH_PAGE,
    SLASHVIBE_DASHBOARD_DISPATCH_SCROLL,
    SLASHVIBE_DASHBOARD_DISPATCH_FOCUS,
    SLASHVIBE_DASHBOARD_DISPATCH_DETAIL,
    SLASHVIBE_DASHBOARD_DISPATCH_DEBUG,
    SLASHVIBE_DASHBOARD_DISPATCH_TASK,
} slashvibe_dashboard_dispatch_action_t;

typedef struct {
    slashvibe_dashboard_dispatch_action_t action;
    const char *value;
} slashvibe_dashboard_dispatch_value_t;

bool slashvibe_dashboard_command_parse_dispatch_value(const char *arg,
                                                      slashvibe_dashboard_dispatch_value_t *out_value);

#ifdef __cplusplus
}
#endif
