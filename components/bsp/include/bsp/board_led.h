#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool supported;
    bool enabled;
    int gpio;
    bool active_low;
} board_led_status_t;

/* Called once before starting USB; first preload the shutdown level, then enable the output, and restart with the default state.
 * When GPIO is configured to be a negative value, it returns ESP_ERR_NOT_SUPPORTED, and GPIO is skipped during access.
 * The initialization is initiated by the BSP, and the caller must complete it before the consumer starts. Subsequent tasks can be directly set/get.
 * Multiple writers are coordinated according to the application policy, and the status is always read back via GPIO. */
esp_err_t board_led_init(void);
esp_err_t board_led_set_enabled(bool enabled);

/* The "enabled" value comes from the GPIO field; it cannot be treated as a confirmed status when an error is returned. */
esp_err_t board_led_get_status(board_led_status_t *status);

#ifdef __cplusplus
}
#endif
