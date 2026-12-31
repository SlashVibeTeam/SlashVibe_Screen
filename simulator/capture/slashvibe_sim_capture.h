#pragma once

#include <stdbool.h>

#include "SDL.h"
#include "lvgl.h"

bool sv_sim_capture_prepare_directory(const char *path);
/* Fails when a page draws in the columns behind the cover. Set full_panel for
 * a plugin stream, whose frames fill the whole panel. */
bool sv_sim_capture_bmp(lv_display_t *display, const char *path, bool full_panel);
