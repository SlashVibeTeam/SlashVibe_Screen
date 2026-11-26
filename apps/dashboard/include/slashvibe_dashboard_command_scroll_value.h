#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_DASHBOARD_SCROLL_BY = 0,
    SLASHVIBE_DASHBOARD_SCROLL_TOP,
    SLASHVIBE_DASHBOARD_SCROLL_BOTTOM,
} slashvibe_dashboard_scroll_action_t;

typedef struct {
    slashvibe_dashboard_scroll_action_t action;
    int32_t delta_y;
} slashvibe_dashboard_scroll_value_t;

bool slashvibe_dashboard_command_parse_scroll_value(const char *value,
                                                    slashvibe_dashboard_scroll_value_t *out_value);

#ifdef __cplusplus
}
#endif
