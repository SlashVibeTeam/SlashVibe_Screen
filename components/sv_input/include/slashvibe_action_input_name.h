#pragma once

#include <stdbool.h>

#include "slashvibe_action_input.h"

#ifdef __cplusplus
extern "C" {
#endif

bool slashvibe_action_input_from_name(const char *name,
                                      slashvibe_action_input_t *out_input);

#ifdef __cplusplus
}
#endif
