#include "slashvibe_dashboard_lvgl_reading_marker.h"

#include <stddef.h>

uint32_t sv_dashboard_lvgl_reading_marker_key(const char *text)
{
    if(text == NULL) text = "";
    uint32_t hash = 2166136261U;
    while(*text != '\0') {
        hash ^= (uint8_t)*text++;
        hash *= 16777619U;
    }
    return hash != 0U ? hash : 1U;
}

int32_t sv_dashboard_lvgl_reading_marker_rebase_delta(
    uint32_t previous_key,
    int32_t previous_top,
    uint8_t previous_index,
    const uint32_t *next_keys,
    const int32_t *next_tops,
    uint8_t next_count)
{
    if(previous_key == 0U || next_keys == NULL || next_tops == NULL ||
       next_count == 0U) {
        return 0;
    }
    if(previous_index < next_count &&
       next_keys[previous_index] == previous_key) {
        return next_tops[previous_index] - previous_top;
    }

    int16_t best_index = -1;
    uint8_t best_distance = UINT8_MAX;
    for(uint8_t index = 0U; index < next_count; ++index) {
        if(next_keys[index] != previous_key) continue;
        uint8_t distance = index > previous_index ?
            (uint8_t)(index - previous_index) :
            (uint8_t)(previous_index - index);
        if(best_index < 0 || distance < best_distance) {
            best_index = (int16_t)index;
            best_distance = distance;
        }
    }
    return best_index >= 0 ? next_tops[best_index] - previous_top : 0;
}

int8_t sv_dashboard_lvgl_reading_marker_index(const int32_t *section_tops,
                                               const int32_t *section_heights,
                                               uint8_t section_count,
                                               int32_t scroll_offset,
                                               int32_t viewport_height)
{
    if(section_tops == NULL || section_heights == NULL ||
       section_count == 0U || viewport_height <= 0) {
        return -1;
    }
    if(scroll_offset < 0) scroll_offset = 0;

    if(scroll_offset <= section_tops[0]) return 0;

    int64_t content_bottom = (int64_t)section_tops[section_count - 1U] +
                             section_heights[section_count - 1U];
    if((int64_t)scroll_offset + viewport_height >= content_bottom) {
        return (int8_t)(section_count - 1U);
    }

    int64_t reading_anchor = (int64_t)scroll_offset +
                             ((int64_t)viewport_height * 2) / 5;
    for(uint8_t index = 0U; index < section_count; ++index) {
        int64_t section_bottom = (int64_t)section_tops[index] +
                                 section_heights[index];
        if(section_bottom > reading_anchor) return (int8_t)index;
    }
    return (int8_t)(section_count - 1U);
}
