#include "slashvibe_provider_assets.h"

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
