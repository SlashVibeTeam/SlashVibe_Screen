#include "slashvibe_hostlink_adapter_map.h"

sv_app_connection_t sv_hostlink_adapter_connection_from_status(slashvibe_hostlink_status_t status)
{
    switch(status) {
    case SLASHVIBE_HOSTLINK_HAS_CARD:
        return SV_APP_CONNECTION_READY;
    case SLASHVIBE_HOSTLINK_NO_AGENT:
        return SV_APP_CONNECTION_NO_AGENT;
    case SLASHVIBE_HOSTLINK_DISCONNECTED:
    default:
        return SV_APP_CONNECTION_DISCONNECTED;
    }
}

sv_host_provider_t sv_hostlink_adapter_provider_from_hostlink(slashvibe_provider_t provider)
{
    switch(provider) {
    case SLASHVIBE_PROVIDER_CLAUDE_CODE:
        return SV_HOST_PROVIDER_CLAUDE;
    case SLASHVIBE_PROVIDER_CODEX_CLI:
        return SV_HOST_PROVIDER_CODEX;
    case SLASHVIBE_PROVIDER_CODEX_APP:
        return SV_HOST_PROVIDER_CODEX_APP;
    case SLASHVIBE_PROVIDER_GEMINI_CLI:
        return SV_HOST_PROVIDER_GEMINI;
    case SLASHVIBE_PROVIDER_CURSOR_AGENT:
        return SV_HOST_PROVIDER_CURSOR;
    case SLASHVIBE_PROVIDER_UNKNOWN:
    default:
        return SV_HOST_PROVIDER_UNKNOWN;
    }
}

sv_host_task_state_t sv_hostlink_adapter_task_state_from_hostlink(slashvibe_board_state_t state)
{
    switch(state) {
    case SLASHVIBE_BOARD_IDLE:
        return SV_HOST_TASK_IDLE;
    case SLASHVIBE_BOARD_RUN:
        return SV_HOST_TASK_RUN;
    case SLASHVIBE_BOARD_CHECK:
        return SV_HOST_TASK_CHECK;
    case SLASHVIBE_BOARD_INPUT:
        return SV_HOST_TASK_INPUT;
    case SLASHVIBE_BOARD_APPROVE:
        return SV_HOST_TASK_APPROVE;
    case SLASHVIBE_BOARD_ERROR:
        return SV_HOST_TASK_ERROR;
    default:
        return SV_HOST_TASK_IDLE;
    }
}
