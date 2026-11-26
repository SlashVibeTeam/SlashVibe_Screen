#include "slashvibe_dashboard_command_adapter_page_callbacks.h"

void slashvibe_dashboard_command_adapter_set_page(large_dashboard_page_t page, void *user_ctx)
{
    (void)user_ctx;
    large_dashboard_set_page(page);
}

large_dashboard_page_t slashvibe_dashboard_command_adapter_get_page(void *user_ctx)
{
    (void)user_ctx;
    return large_dashboard_get_page();
}

const char *slashvibe_dashboard_command_adapter_page_name(large_dashboard_page_t page,
                                                          void *user_ctx)
{
    (void)user_ctx;
    return large_dashboard_page_name(page);
}

void slashvibe_dashboard_command_adapter_next_page(void *user_ctx)
{
    (void)user_ctx;
    large_dashboard_next_page();
}

void slashvibe_dashboard_command_adapter_prev_page(void *user_ctx)
{
    (void)user_ctx;
    large_dashboard_prev_page();
}
