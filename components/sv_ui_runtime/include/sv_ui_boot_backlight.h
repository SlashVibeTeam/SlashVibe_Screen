#pragma once
#include <stdint.h>
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Serial calls at the startup layer. Follow the pattern of 20% at the initial stage, 8% per step, and 18 ms intervals.
 * Return the first hardware error; initial returns the initial brightness value, which cannot be used to replace the hardware success result.
 * Fade still completes the original bounded steps, without adding new tasks or changing device settings. */
esp_err_t sv_ui_boot_backlight_show(uint8_t target, uint8_t *initial);
esp_err_t sv_ui_boot_backlight_fade(uint8_t initial, uint8_t target);
#ifdef __cplusplus
}
#endif
