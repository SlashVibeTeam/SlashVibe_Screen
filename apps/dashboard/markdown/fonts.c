#include "sv_dashboard_markdown_fonts.h"
#include "markdown_fonts.h"
#include "slashvibe_ui_fonts.h"

LV_FONT_DECLARE(slashvibe_font_geist_regular_24);
LV_FONT_DECLARE(slashvibe_font_geist_medium_24);
LV_FONT_DECLARE(slashvibe_font_geist_medium_28);
LV_FONT_DECLARE(space_grotesk_700_32);
/* Flash-budget profile: reuse the existing device CJK glyphs and fallback chains. */
sv_md_fonts_t sv_dashboard_markdown_fonts(void)
{
    sv_md_fonts_t fonts = sv_md_latin_fonts();
    /* Technical symbols and Unicode spaces also occur in Latin-only blocks. */
    fonts.body = sv_ui_font_with_cjk_fallback(fonts.body);
    fonts.strong = sv_ui_font_with_cjk_fallback(fonts.strong);
    fonts.heading = sv_ui_font_with_cjk_fallback(fonts.heading);
    fonts.heading2 = sv_ui_font_with_cjk_fallback(fonts.heading2);
    fonts.heading3 = sv_ui_font_with_cjk_fallback(fonts.heading3);
    fonts.code = sv_ui_font_with_cjk_fallback(fonts.code);
    fonts.bullet = sv_ui_font_with_cjk_fallback(fonts.bullet);
    fonts.cjk_body = sv_ui_font_with_cjk_fallback(&slashvibe_font_geist_regular_24);
    /* Inline emphasis must retain the body's 24 px scale and CJK fallback.
     * The device pack has no separate bold CJK face; use the same CJK glyphs
     * and a heavier Latin face instead of borrowing the larger mission title. */
    fonts.cjk_strong = sv_ui_font_with_cjk_fallback(&slashvibe_font_geist_medium_24);
    fonts.cjk_heading = sv_ui_font_with_cjk_fallback(&space_grotesk_700_32);
    fonts.cjk_heading2 = sv_ui_font_with_mission_cjk_fallback(&slashvibe_font_geist_medium_28);
    fonts.cjk_heading3 = fonts.cjk_body;
    fonts.cjk_code = fonts.cjk_body;
    fonts.cjk_link = fonts.cjk_body;
    /* Older schema-1 external packs still need the existing icon fallback. */
    lv_font_glyph_dsc_t arrow;
    fonts.native_cjk_arrow = lv_font_get_glyph_dsc(fonts.cjk_body,&arrow,0x2192,0) && !arrow.is_placeholder;
    fonts.constrained_cjk = true;
    return fonts;
}
