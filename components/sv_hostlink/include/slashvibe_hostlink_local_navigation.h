#pragma once

#include <stdint.h>

typedef struct {
    uint32_t revision;
    uint32_t changed_ms;
} sv_local_navigation_snapshot_t;

/* Only the boundary for session switching is returned; USB RX does not operate LVGL, and the UI owner should apply it accordingly. */
sv_local_navigation_snapshot_t slashvibe_hostlink_local_navigation(void);
