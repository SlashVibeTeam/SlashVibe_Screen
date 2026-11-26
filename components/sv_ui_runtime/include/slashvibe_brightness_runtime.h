#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Task context; The write operation waits for a maximum of 25 ms for the lock. Only the target brightness is updated during sleep.
 * The backlight will only be restored after the wake-up is successful; "current" refers to the logical brightness, and "actual" refers to the drive read-back value. */
esp_err_t sv_brightness_runtime_apply(uint8_t brightness_percent);
esp_err_t sv_brightness_runtime_set_host_display_asleep(bool asleep);
uint8_t sv_brightness_runtime_current(void);
int sv_brightness_runtime_actual(void);

#ifdef __cplusplus
}
#endif
