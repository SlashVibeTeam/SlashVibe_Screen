#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Only one launch task can exist for the same endpoint. Parameters will be executed after being copied. No task will be launched if the return is busy or the creation fails.
 * The original CDC connection should be reconnected. The port is attributed to the original BSP/diagnostic implementation, and it is not closed through this connection layer. */
bool usb_lcd_start_runtime_is_main_busy(void);
esp_err_t usb_lcd_start_runtime_queue_main(const char *profile);
bool usb_lcd_start_runtime_is_small_busy(void);
esp_err_t usb_lcd_start_runtime_queue_small(void);

#ifdef __cplusplus
}
#endif
