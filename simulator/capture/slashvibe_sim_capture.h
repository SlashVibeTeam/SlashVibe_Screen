#pragma once

#include <stdbool.h>

#include "SDL.h"
#include "lvgl.h"

bool sv_sim_capture_prepare_directory(const char *path);
bool sv_sim_capture_bmp(lv_display_t *display, const char *path);
