#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_DASHBOARD_DETAIL_OPEN = 0,
    SLASHVIBE_DASHBOARD_DETAIL_CLOSE,
} slashvibe_dashboard_detail_action_t;

bool slashvibe_dashboard_command_parse_detail_value(const char *value,
                                                    slashvibe_dashboard_detail_action_t *out_action);

#ifdef __cplusplus
}
#endif
