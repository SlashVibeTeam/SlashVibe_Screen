#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_dashboard_command_adapter_scroll_by(int32_t delta_y, void *user_ctx);
void slashvibe_dashboard_command_adapter_scroll_to_top(void *user_ctx);
void slashvibe_dashboard_command_adapter_scroll_to_bottom(void *user_ctx);
int32_t slashvibe_dashboard_command_adapter_get_scroll_y(void *user_ctx);

#ifdef __cplusplus
}
#endif
