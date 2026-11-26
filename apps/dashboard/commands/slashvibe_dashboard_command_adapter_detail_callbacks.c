#include "slashvibe_dashboard_command_adapter_detail_callbacks.h"

#include "large_dashboard.h"

void slashvibe_dashboard_command_adapter_open_detail(void *user_ctx)
{
    (void)user_ctx;
    large_dashboard_open_detail();
}

bool slashvibe_dashboard_command_adapter_get_detail_interaction(
    sv_detail_interaction_t *out_interaction,
    void *user_ctx)
{
    (void)user_ctx;
    return large_dashboard_get_detail_interaction(out_interaction);
}

bool slashvibe_dashboard_command_adapter_get_detail_history(
    uint8_t *out_count,
    int8_t *out_active_index,
    void *user_ctx)
{
    (void)user_ctx;
    return large_dashboard_get_detail_history_inspection(out_count,
                                                         out_active_index);
}
