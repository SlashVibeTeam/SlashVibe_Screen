#pragma once

#include <stdbool.h>

#include "display_lifecycle.h"

#ifdef __cplusplus
extern "C" {
#endif

display_lifecycle_phase_t display_lifecycle_phase_after_boot_completion(
    display_lifecycle_phase_t current);
bool display_lifecycle_phase_allows_debug_image(display_lifecycle_phase_t phase);

#ifdef __cplusplus
}
#endif
