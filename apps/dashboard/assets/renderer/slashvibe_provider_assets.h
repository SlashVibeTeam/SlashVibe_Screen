#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_app_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const lv_image_dsc_t *image;
    const char *initials;
    uint8_t width;
    uint8_t height;
    int8_t optical_y;
    bool recolor_to_text;
} sv_ui_provider_visual_t;

/* Provider identity is the only page-facing asset lookup key. */
const sv_ui_provider_visual_t *sv_ui_provider_visual(sv_host_provider_t provider);

#ifdef __cplusplus
}
#endif
