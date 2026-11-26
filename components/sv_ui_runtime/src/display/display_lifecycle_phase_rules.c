#include "display_lifecycle_phase_rules.h"

display_lifecycle_phase_t display_lifecycle_phase_after_boot_completion(
    display_lifecycle_phase_t current)
{
    return current == DISPLAY_LIFECYCLE_PHASE_BOOT ?
           DISPLAY_LIFECYCLE_PHASE_NORMAL :
           current;
}

bool display_lifecycle_phase_allows_debug_image(display_lifecycle_phase_t phase)
{
    return phase == DISPLAY_LIFECYCLE_PHASE_NORMAL;
}
