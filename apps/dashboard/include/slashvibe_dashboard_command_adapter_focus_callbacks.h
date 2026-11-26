#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_dashboard_command_adapter_focus_next(void *user_ctx);
void slashvibe_dashboard_command_adapter_focus_prev(void *user_ctx);
void slashvibe_dashboard_command_adapter_focus_set(uint8_t index, void *user_ctx);
uint8_t slashvibe_dashboard_command_adapter_get_focus(void *user_ctx);
uint8_t slashvibe_dashboard_command_adapter_get_count(void *user_ctx);

#ifdef __cplusplus
}
#endif
