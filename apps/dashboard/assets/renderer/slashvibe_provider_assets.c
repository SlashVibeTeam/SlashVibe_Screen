#include "slashvibe_provider_assets.h"

#include "agent_icons.h"

LV_IMAGE_DECLARE(slashvibe_img_claude_40);
LV_IMAGE_DECLARE(slashvibe_img_codex_40);

static const sv_ui_provider_visual_t k_provider_unknown = {
    .image = NULL,
    .initials = "?",
    .width = 0U,
    .height = 0U,
    .optical_y = 0,
    .recolor_to_text = false,
};

static const sv_ui_provider_visual_t k_provider_claude = {
    .image = &slashvibe_img_claude_40,
    .initials = "CL",
    .width = 40U,
    .height = 40U,
    /* The artwork in the 40 px image is centered at y ≈ 24. The image bounds are centered at 19.5. */
    .optical_y = -4,
    .recolor_to_text = false,
};

static const sv_ui_provider_visual_t k_provider_codex = {
    .image = &slashvibe_img_codex_40,
    .initials = "CX",
    .width = 40U,
    .height = 40U,
    /* The artwork in the 40 px image is centered at y ≈ 24. The image bounds are centered at 19.5. */
    .optical_y = -4,
    .recolor_to_text = false,
};

static const sv_ui_provider_visual_t k_provider_gemini = {
    .image = NULL,
    .initials = "GE",
    .width = 0U,
    .height = 0U,
    .optical_y = 0,
    .recolor_to_text = false,
};

static const sv_ui_provider_visual_t k_provider_cursor = {
    .image = NULL,
    .initials = "CU",
    .width = 0U,
    .height = 0U,
    .optical_y = 0,
    .recolor_to_text = false,
};

const sv_ui_provider_visual_t *sv_ui_provider_visual(sv_host_provider_t provider)
{
    switch(provider) {
    case SV_HOST_PROVIDER_CLAUDE:
        return &k_provider_claude;
    case SV_HOST_PROVIDER_CODEX:
    case SV_HOST_PROVIDER_CODEX_APP:
        return &k_provider_codex;
    case SV_HOST_PROVIDER_GEMINI:
        return &k_provider_gemini;
    case SV_HOST_PROVIDER_CURSOR:
        return &k_provider_cursor;
    case SV_HOST_PROVIDER_UNKNOWN:
    default:
        return &k_provider_unknown;
    }
}

const lv_image_dsc_t *sv_ui_mission_agent_icon(sv_host_provider_t provider)
{
    static const lv_image_dsc_t *const icons[SLASHVIBE_TASK_PROVIDER_COUNT] = {
        [SLASHVIBE_PROVIDER_CLAUDE_CODE] = &sv_agent_icon_claude_code,
        [SLASHVIBE_PROVIDER_CODEX_CLI] = &sv_agent_icon_codex,
        [SLASHVIBE_PROVIDER_GEMINI_CLI] = &sv_agent_icon_gemini_cli,
        [SLASHVIBE_PROVIDER_CURSOR_AGENT] = &sv_agent_icon_cursor,
        [SLASHVIBE_PROVIDER_CODEX_APP] = &sv_agent_icon_codex,
        [SLASHVIBE_PROVIDER_ANTIGRAVITY] = &sv_agent_icon_antigravity,
        [SLASHVIBE_PROVIDER_CLAUDE] = &sv_agent_icon_claude,
        [SLASHVIBE_PROVIDER_CLINE] = &sv_agent_icon_cline,
        [SLASHVIBE_PROVIDER_CODEBUDDY] = &sv_agent_icon_codebuddy,
        [SLASHVIBE_PROVIDER_DEVIN] = &sv_agent_icon_devin,
        [SLASHVIBE_PROVIDER_DSH] = &sv_agent_icon_dsh,
        [SLASHVIBE_PROVIDER_GITHUB_COPILOT] = &sv_agent_icon_github_copilot,
        [SLASHVIBE_PROVIDER_GROK_BOT] = &sv_agent_icon_grok_bot,
        [SLASHVIBE_PROVIDER_HERMES_AGENT] = &sv_agent_icon_hermes_agent,
        [SLASHVIBE_PROVIDER_JUNIE] = &sv_agent_icon_junie,
        [SLASHVIBE_PROVIDER_KILO_CODE] = &sv_agent_icon_kilo_code,
        [SLASHVIBE_PROVIDER_KIMI_CODE] = &sv_agent_icon_kimi_code,
        [SLASHVIBE_PROVIDER_KIRO] = &sv_agent_icon_kiro,
        [SLASHVIBE_PROVIDER_OPENCLAW] = &sv_agent_icon_openclaw,
        [SLASHVIBE_PROVIDER_OPENCODE] = &sv_agent_icon_opencode,
        [SLASHVIBE_PROVIDER_OPENHANDS] = &sv_agent_icon_openhands,
        [SLASHVIBE_PROVIDER_PI_AGENT] = &sv_agent_icon_pi_agent,
        [SLASHVIBE_PROVIDER_QODER] = &sv_agent_icon_qoder,
        [SLASHVIBE_PROVIDER_QWEN_CODE] = &sv_agent_icon_qwen_code,
        [SLASHVIBE_PROVIDER_ROO_CODE] = &sv_agent_icon_roo_code,
        [SLASHVIBE_PROVIDER_TRAE] = &sv_agent_icon_trae,
        [SLASHVIBE_PROVIDER_WINDSURF] = &sv_agent_icon_windsurf,
        /* Grok Build shares the Cursor mark, not the Grok Bot one. */
        [SLASHVIBE_PROVIDER_GROK_BUILD] = &sv_agent_icon_cursor,
    };
    return (unsigned)provider < SLASHVIBE_TASK_PROVIDER_COUNT ? icons[provider] : NULL;
}
