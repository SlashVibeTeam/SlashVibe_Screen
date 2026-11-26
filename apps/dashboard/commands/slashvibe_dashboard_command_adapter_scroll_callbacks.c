#include "slashvibe_dashboard_command_adapter_scroll_callbacks.h"

#include "large_dashboard.h"

void slashvibe_dashboard_command_adapter_scroll_by(int32_t delta_y, void *user_ctx)
{
    (void)user_ctx;
    large_dashboard_scroll_by(delta_y);
}

void slashvibe_dashboard_command_adapter_scroll_to_top(void *user_ctx)
{
    (void)user_ctx;
    large_dashboard_scroll_to_top();
}

void slashvibe_dashboard_command_adapter_scroll_to_bottom(void *user_ctx)
{
    (void)user_ctx;
    large_dashboard_scroll_to_bottom();
}

int32_t slashvibe_dashboard_command_adapter_get_scroll_y(void *user_ctx)
{
    (void)user_ctx;
    return large_dashboard_get_scroll_y();
}
