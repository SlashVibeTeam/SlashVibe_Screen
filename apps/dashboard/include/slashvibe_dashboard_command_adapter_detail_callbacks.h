#pragma once

#include <stdbool.h>

#include "slashvibe_detail_interaction.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_dashboard_command_adapter_open_detail(void *user_ctx);
bool slashvibe_dashboard_command_adapter_get_detail_interaction(
    sv_detail_interaction_t *out_interaction,
    void *user_ctx);
bool slashvibe_dashboard_command_adapter_get_detail_history(
    uint8_t *out_count,
    int8_t *out_active_index,
    void *user_ctx);

#ifdef __cplusplus
}
#endif
