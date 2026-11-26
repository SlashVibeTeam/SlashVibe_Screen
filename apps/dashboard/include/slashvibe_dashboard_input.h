#pragma once

#include <stdint.h>

#include "slashvibe_joystick_mapping.h"

#ifdef __cplusplus
extern "C" {
#endif

uint32_t sv_dashboard_input_map_key(const sv_joystick_mapping_t *mapping,
                                    uint32_t physical_key);

#ifdef __cplusplus
}
#endif
