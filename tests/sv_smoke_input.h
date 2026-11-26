#pragma once
#include "sv_input.h"

/* Called via normal UI input: Only fast-check samples are intercepted, and other inputs are still sent to the selected application.
 * Even late fast-check samples after the timeout will not be displayed on the application page. */
bool sv_smoke_input_observe(const sv_input_sample_t *sample);
