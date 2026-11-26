#pragma once
#include "markdown_view.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Component-owned default Latin typography. Supply another table to the view
 * when device fonts or a different application typography are required. */
sv_md_fonts_t sv_md_latin_fonts(void);
#ifdef __cplusplus
}
#endif
