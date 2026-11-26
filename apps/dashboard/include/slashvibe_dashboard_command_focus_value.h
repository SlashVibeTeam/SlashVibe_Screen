#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_DASHBOARD_FOCUS_NEXT = 0,
    SLASHVIBE_DASHBOARD_FOCUS_PREV,
    SLASHVIBE_DASHBOARD_FOCUS_SET,
} slashvibe_dashboard_focus_action_t;

typedef struct {
    slashvibe_dashboard_focus_action_t action;
    uint8_t index;
} slashvibe_dashboard_focus_value_t;

bool slashvibe_dashboard_command_parse_focus_value(const char *value,
                                                   slashvibe_dashboard_focus_value_t *out_value);

#ifdef __cplusplus
}
#endif
