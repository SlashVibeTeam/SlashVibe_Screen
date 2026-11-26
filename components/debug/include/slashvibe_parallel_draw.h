#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lvgl.h"

/* The `begin/end` are called by the original drawing worker pairing; the `attach` and `tile/column` modifications belong to the UI task.
 * This module records and adjusts the existing LVGL workers, without creating additional rendering tasks. */
void sv_parallel_draw_begin(void);
void sv_parallel_draw_end(void);
void sv_parallel_draw_attach(lv_display_t *display);
bool sv_parallel_draw_set_tiles(uint32_t count);
bool sv_parallel_draw_set_columns(bool enabled);
void sv_parallel_draw_format(char *buffer, size_t size);
