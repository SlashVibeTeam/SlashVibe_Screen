#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int8_t sv_dashboard_lvgl_reading_marker_index(const int32_t *section_tops,
                                               const int32_t *section_heights,
                                               uint8_t section_count,
                                               int32_t scroll_offset,
                                               int32_t viewport_height);
uint32_t sv_dashboard_lvgl_reading_marker_key(const char *text);
int32_t sv_dashboard_lvgl_reading_marker_rebase_delta(
    uint32_t previous_key,
    int32_t previous_top,
    uint8_t previous_index,
    const uint32_t *next_keys,
    const int32_t *next_tops,
    uint8_t next_count);

#ifdef __cplusplus
}
#endif
