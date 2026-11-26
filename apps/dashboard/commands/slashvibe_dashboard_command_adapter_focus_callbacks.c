#include "slashvibe_dashboard_command_adapter_focus_callbacks.h"

#include "large_dashboard.h"

void slashvibe_dashboard_command_adapter_focus_next(void *user_ctx)
{
    (void)user_ctx;
    large_dashboard_focus_next();
}

void slashvibe_dashboard_command_adapter_focus_prev(void *user_ctx)
{
    (void)user_ctx;
    large_dashboard_focus_prev();
}

void slashvibe_dashboard_command_adapter_focus_set(uint8_t index, void *user_ctx)
{
    (void)user_ctx;
    large_dashboard_focus_set(index);
}

uint8_t slashvibe_dashboard_command_adapter_get_focus(void *user_ctx)
{
    (void)user_ctx;
    return large_dashboard_get_focus();
}

uint8_t slashvibe_dashboard_command_adapter_get_count(void *user_ctx)
{
    (void)user_ctx;
    return large_dashboard_get_count();
}
