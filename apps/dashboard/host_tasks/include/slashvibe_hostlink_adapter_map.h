#pragma once

#include "slashvibe_app_state.h"
#include "slashvibe_hostlink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

sv_app_connection_t sv_hostlink_adapter_connection_from_status(slashvibe_hostlink_status_t status);
sv_host_provider_t sv_hostlink_adapter_provider_from_hostlink(slashvibe_provider_t provider);
sv_host_task_state_t sv_hostlink_adapter_task_state_from_hostlink(slashvibe_board_state_t state);

#ifdef __cplusplus
}
#endif
