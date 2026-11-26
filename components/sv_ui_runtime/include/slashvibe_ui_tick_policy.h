#pragma once

#include <stdbool.h>

static inline bool sv_ui_tick_should_pause(bool lifecycle_paused,
                                           bool ota_active,
                                           bool debug_image_visible)
{
    return lifecycle_paused || ota_active || debug_image_visible;
}
