#include "slashvibe_app_state.h"

const char *sv_app_connection_status_text(sv_app_connection_t connection)
{
    switch(connection) {
    case SV_APP_CONNECTION_NO_AGENT:
        return "No Agent Running";
    case SV_APP_CONNECTION_READY:
        return "No agent cards";
    case SV_APP_CONNECTION_DISCONNECTED:
    default:
        return "Open SlashVibe on your computer";
    }
}

const char *sv_app_host_platform_name(sv_app_host_platform_t platform)
{
    return platform == SV_APP_HOST_PLATFORM_WINDOWS ? "Windows" : "Mac";
}

const char *sv_app_provider_name(sv_host_provider_t provider)
{
    return slashvibe_provider_name(provider);
}

const char *sv_app_task_state_name(sv_host_task_state_t state)
{
    switch(state) {
    case SV_HOST_TASK_RUN:
        return "RUN";
    case SV_HOST_TASK_CHECK:
        return "CHECK";
    case SV_HOST_TASK_INPUT:
        return "INPUT";
    case SV_HOST_TASK_APPROVE:
        return "APPROVE";
    case SV_HOST_TASK_ERROR:
        return "ERROR";
    case SV_HOST_TASK_UNKNOWN:
        return "UNKNOWN";
    case SV_HOST_TASK_IDLE:
    default:
        return "IDLE";
    }
}
