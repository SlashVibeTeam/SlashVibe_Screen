#include "display_runtime_animation.h"

#include "display_lifecycle.h"
#include "slashvibe_ui_runtime.h"

display_runtime_animation_block_t display_runtime_overlay_animation_block(void)
{
    sv_ui_activity_t activity;
    sv_ui_runtime_read_activity(&activity);
    if(activity.fade_active) {
        return DISPLAY_RUNTIME_ANIMATION_BLOCK_FADE;
    }
    if(display_lifecycle_animation_paused()) {
        return DISPLAY_RUNTIME_ANIMATION_BLOCK_LIFECYCLE;
    }
    if(activity.ota_active) {
        return DISPLAY_RUNTIME_ANIMATION_BLOCK_OTA;
    }
    return DISPLAY_RUNTIME_ANIMATION_BLOCK_NONE;
}

bool display_runtime_overlay_animation_allowed(void)
{
    return display_runtime_overlay_animation_block() == DISPLAY_RUNTIME_ANIMATION_BLOCK_NONE;
}

const char *display_runtime_animation_block_name(display_runtime_animation_block_t block)
{
    switch(block) {
    case DISPLAY_RUNTIME_ANIMATION_BLOCK_NONE:
        return "none";
    case DISPLAY_RUNTIME_ANIMATION_BLOCK_FADE:
        return "fade";
    case DISPLAY_RUNTIME_ANIMATION_BLOCK_LIFECYCLE:
        return "lifecycle";
    case DISPLAY_RUNTIME_ANIMATION_BLOCK_OTA:
        return "ota";
    default:
        return "unknown";
    }
}
