#pragma once

#include <stdbool.h>

#include "slashvibe_dashboard_render_state.h"

#ifdef __cplusplus
extern "C" {
#endif

bool sv_dashboard_core_present(const sv_dashboard_state_t *state,
                               sv_dashboard_render_state_t *render_state);

#ifdef __cplusplus
}
#endif
