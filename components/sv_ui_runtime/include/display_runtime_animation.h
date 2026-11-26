#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DISPLAY_RUNTIME_ANIMATION_BLOCK_NONE = 0,
    DISPLAY_RUNTIME_ANIMATION_BLOCK_FADE,
    DISPLAY_RUNTIME_ANIMATION_BLOCK_LIFECYCLE,
    DISPLAY_RUNTIME_ANIMATION_BLOCK_OTA,
} display_runtime_animation_block_t;

display_runtime_animation_block_t display_runtime_overlay_animation_block(void);
bool display_runtime_overlay_animation_allowed(void);
const char *display_runtime_animation_block_name(display_runtime_animation_block_t block);

#ifdef __cplusplus
}
#endif
