#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool supported;
    bool initialized;
    bool output_enabled;
    bool fault_active;
    bool fault_latched; /* The fault shutdown wait period is true, and it is cleared after the recovery output. */
    int en_gpio;
    int fault_gpio;
} board_pogo_power_status_t;

/**
 * @brief Initialize the board POGO power switch once.
 *
 * The supported panel types are enabled when FAULT# is not valid. The fault will be shut down immediately, and you should wait at least 3 seconds before proceeding.
 * Backend check and recovery; continue shutting down when FAULT# is still valid, and check again after 3 seconds.
 * The initialization error remains disabled, and this startup does not attempt a retry.
 * The BSP initiator first calls this function to establish a shared GPIO ISR service with IRAM markers.
 * For subsequent GPIO users, they can register their own handlers. The lifecycle of the shared service is managed by the BSP.
 */
esp_err_t board_pogo_power_init(void);

/**
 * @brief Read the current POGO power state.
 */
void board_pogo_power_get_status(board_pogo_power_status_t *status);

#ifdef __cplusplus
}
#endif
