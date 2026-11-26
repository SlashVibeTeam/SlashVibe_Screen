#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "slashvibe_mic_control_state.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t slashvibe_mic_event_router_start(void);
bool slashvibe_mic_event_router_is_started(void);
uint32_t slashvibe_mic_event_router_suppressed_input_count(void);

#ifdef __cplusplus
}
#endif
