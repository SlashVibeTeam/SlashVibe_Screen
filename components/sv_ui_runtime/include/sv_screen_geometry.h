#pragma once

/* The panel scans 800 x 480 in landscape. The front cover has equal left and
 * right borders and hides the columns from SV_SCREEN_VISIBLE_W on, so no page
 * draws there. The width is estimated from the cover drawing. Correct it here
 * after measuring a sample. */
enum {
    SV_SCREEN_PANEL_W = 800,
    SV_SCREEN_VISIBLE_W = 755,
    SV_SCREEN_H = 480,
};
