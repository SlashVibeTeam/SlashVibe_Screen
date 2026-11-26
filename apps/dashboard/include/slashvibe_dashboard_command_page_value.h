#pragma once

#include <stdbool.h>

#include "large_dashboard.h"

#ifdef __cplusplus
extern "C" {
#endif

bool slashvibe_dashboard_command_parse_page_value(const char *value,
                                                  large_dashboard_page_t *out_page);

#ifdef __cplusplus
}
#endif
