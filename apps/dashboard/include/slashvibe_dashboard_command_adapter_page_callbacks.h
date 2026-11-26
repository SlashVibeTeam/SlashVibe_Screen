#pragma once

#include "large_dashboard.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_dashboard_command_adapter_set_page(large_dashboard_page_t page, void *user_ctx);
large_dashboard_page_t slashvibe_dashboard_command_adapter_get_page(void *user_ctx);
const char *slashvibe_dashboard_command_adapter_page_name(large_dashboard_page_t page,
                                                          void *user_ctx);
void slashvibe_dashboard_command_adapter_next_page(void *user_ctx);
void slashvibe_dashboard_command_adapter_prev_page(void *user_ctx);

#ifdef __cplusplus
}
#endif
