#pragma once

#include <stdbool.h>

#include "slashvibe_dashboard_command.h"

#ifdef __cplusplus
extern "C" {
#endif

bool slashvibe_dashboard_command_has_ops(const slashvibe_dashboard_command_ops_t *ops);

#ifdef __cplusplus
}
#endif
