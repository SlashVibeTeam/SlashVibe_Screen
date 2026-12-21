#include "slashvibe_hostlink_types.h"

const char *slashvibe_provider_name(slashvibe_provider_t provider)
{
    static const char *const names[SLASHVIBE_TASK_PROVIDER_COUNT] = {
        [SLASHVIBE_PROVIDER_UNKNOWN] = "Unknown",
        [SLASHVIBE_PROVIDER_CLAUDE_CODE] = "Claude Code",
        [SLASHVIBE_PROVIDER_CODEX_CLI] = "Codex CLI",
        [SLASHVIBE_PROVIDER_GEMINI_CLI] = "Gemini CLI",
        [SLASHVIBE_PROVIDER_CURSOR_AGENT] = "Cursor Agent",
        [SLASHVIBE_PROVIDER_CODEX_APP] = "Codex",
        [SLASHVIBE_PROVIDER_ANTIGRAVITY] = "Antigravity",
        [SLASHVIBE_PROVIDER_CLAUDE] = "Claude",
        [SLASHVIBE_PROVIDER_CLINE] = "Cline",
        [SLASHVIBE_PROVIDER_CODEBUDDY] = "CodeBuddy",
        [SLASHVIBE_PROVIDER_DEVIN] = "Devin",
        [SLASHVIBE_PROVIDER_DSH] = "DSH",
        [SLASHVIBE_PROVIDER_GITHUB_COPILOT] = "GitHub Copilot",
        [SLASHVIBE_PROVIDER_GROK_BOT] = "Grok Bot",
        [SLASHVIBE_PROVIDER_HERMES_AGENT] = "Hermes Agent",
        [SLASHVIBE_PROVIDER_JUNIE] = "Junie",
        [SLASHVIBE_PROVIDER_KILO_CODE] = "Kilo Code",
        [SLASHVIBE_PROVIDER_KIMI_CODE] = "Kimi Code",
        [SLASHVIBE_PROVIDER_KIRO] = "Kiro",
        [SLASHVIBE_PROVIDER_OPENCLAW] = "OpenClaw",
        [SLASHVIBE_PROVIDER_OPENCODE] = "OpenCode",
        [SLASHVIBE_PROVIDER_OPENHANDS] = "OpenHands",
        [SLASHVIBE_PROVIDER_PI_AGENT] = "Pi Agent",
        [SLASHVIBE_PROVIDER_QODER] = "Qoder",
        [SLASHVIBE_PROVIDER_QWEN_CODE] = "Qwen Code",
        [SLASHVIBE_PROVIDER_ROO_CODE] = "Roo Code",
        [SLASHVIBE_PROVIDER_TRAE] = "Trae",
        [SLASHVIBE_PROVIDER_WINDSURF] = "Windsurf",
        [SLASHVIBE_PROVIDER_GROK_BUILD] = "Grok Build",
    };
    return (unsigned)provider < SLASHVIBE_TASK_PROVIDER_COUNT ? names[provider] :
        names[SLASHVIBE_PROVIDER_UNKNOWN];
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
