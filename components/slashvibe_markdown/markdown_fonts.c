#include "markdown_fonts.h"
LV_FONT_DECLARE(md_space_regular_30);
LV_FONT_DECLARE(md_geist_semibold_36);
LV_FONT_DECLARE(md_geist_semibold_32);
LV_FONT_DECLARE(md_geist_medium_30);
LV_FONT_DECLARE(md_geist_semibold_30);
LV_FONT_DECLARE(md_geist_light_30);
LV_FONT_DECLARE(md_geist_mono_26);
sv_md_fonts_t sv_md_latin_fonts(void) {
    return (sv_md_fonts_t){.body=&md_geist_light_30,.strong=&md_geist_semibold_30,
        .heading=&md_geist_semibold_36,.heading2=&md_geist_semibold_32,
        .heading3=&md_geist_medium_30,.code=&md_geist_mono_26,
        .bullet=&md_space_regular_30,.native_arrow=true};
}
