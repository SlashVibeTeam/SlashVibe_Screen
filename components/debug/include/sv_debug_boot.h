#pragma once
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif
/* The startup layers are called in the original order. The selected diagnostic mode continues to run until a restart, and no second UI task is created.
 * The native GPIO operations are handled by BSP; color image objects are processed by the existing LVGL workers. All default configurations are skipped. */
void sv_debug_boot_run_minimal_gpio_heartbeat(void);
void sv_debug_boot_run_ota_first(void);
void sv_debug_boot_run_backlight_gpio(void);
void sv_debug_boot_run_heartbeat(void);
void sv_debug_boot_run_internal_pattern(void);
esp_err_t sv_debug_display_bringup(void);
#ifdef __cplusplus
}
#endif
