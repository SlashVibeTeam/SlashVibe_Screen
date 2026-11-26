#include "slashvibe_hostlink_types.h"

const char *slashvibe_provider_name(slashvibe_provider_t provider)
{
    switch(provider) {
    case SLASHVIBE_PROVIDER_CODEX_CLI:
        return "Codex CLI";
    case SLASHVIBE_PROVIDER_CODEX_APP:
        return "Codex";
    case SLASHVIBE_PROVIDER_CLAUDE_CODE:
        return "Claude Code";
    case SLASHVIBE_PROVIDER_GEMINI_CLI:
        return "Gemini CLI";
    case SLASHVIBE_PROVIDER_CURSOR_AGENT:
        return "Cursor Agent";
    case SLASHVIBE_PROVIDER_UNKNOWN:
    default:
        return "Unknown";
    }
}

const char *slashvibe_board_state_name(slashvibe_board_state_t state)
{
    switch(state) {
    case SLASHVIBE_BOARD_IDLE:
        return "IDLE";
    case SLASHVIBE_BOARD_RUN:
        return "RUN";
    case SLASHVIBE_BOARD_CHECK:
        return "CHECK";
    case SLASHVIBE_BOARD_INPUT:
        return "INPUT";
    case SLASHVIBE_BOARD_APPROVE:
        return "APPROVE";
    case SLASHVIBE_BOARD_ERROR:
        return "ERROR";
    default:
        return "RUN";
    }
}

const char *slashvibe_hostlink_status_name(slashvibe_hostlink_status_t status)
{
    switch(status) {
    case SLASHVIBE_HOSTLINK_HAS_CARD:
        return "cards";
    case SLASHVIBE_HOSTLINK_NO_AGENT:
        return "no-agent";
    case SLASHVIBE_HOSTLINK_DISCONNECTED:
    default:
        return "disconnected";
    }
}
