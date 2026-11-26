#pragma once

#include <stdbool.h>

#include "slashvibe_app_state.h"
#include "slashvibe_hostlink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

void sv_app_workspace_from_hostlink(sv_app_workspace_t *out,
                                    slashvibe_hostlink_status_t status,
                                    const slashvibe_cards_state_t *cards);
bool sv_hostlink_cards_content_equal(const slashvibe_cards_state_t *lhs,
                                     const slashvibe_cards_state_t *rhs);

#ifdef __cplusplus
}
#endif
