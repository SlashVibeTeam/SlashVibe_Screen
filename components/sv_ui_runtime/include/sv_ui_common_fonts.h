#pragma once

#include "slashvibe_ui_fonts.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The font shared by both systems and applications; only used in UI tasks through the font fallback interface. */
LV_FONT_DECLARE(slashvibe_font_geist_medium_14);
LV_FONT_DECLARE(space_grotesk_500_20);
LV_FONT_DECLARE(space_grotesk_700_20);
LV_FONT_DECLARE(space_grotesk_700_28);
#define SV_UI_CJK_FONT(font) sv_ui_font_with_cjk_fallback(&(font))
#define SV_UI_FONT_GEIST_MEDIUM_14 SV_UI_CJK_FONT(slashvibe_font_geist_medium_14)
#define SV_UI_FONT_SPACE_GROTESK_MEDIUM_20 SV_UI_CJK_FONT(space_grotesk_500_20)
#define SV_UI_FONT_SPACE_GROTESK_BOLD_20 SV_UI_CJK_FONT(space_grotesk_700_20)
#define SV_UI_FONT_SPACE_GROTESK_BOLD_28 SV_UI_CJK_FONT(space_grotesk_700_28)

#ifdef __cplusplus
}
#endif
