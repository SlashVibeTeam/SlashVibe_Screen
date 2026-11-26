#pragma once
#include <stdint.h>
#include "esp_timer.h"

/* The scheduler should provide an absolute deadline of no more than 60 seconds per round; each wait should use the remaining budget. */
static inline uint32_t sv_smoke_remaining_ms(int64_t deadline_us)
{
    int64_t remaining = deadline_us - esp_timer_get_time();
    return remaining > 0 ? (uint32_t)(remaining / 1000) : 0;
}
