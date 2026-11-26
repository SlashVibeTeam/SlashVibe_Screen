#pragma once
#include "bsp/display_native.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    BSP_DISPLAY_DIAGNOSTIC_VENDOR,
    BSP_DISPLAY_DIAGNOSTIC_COMMAND,
    BSP_DISPLAY_DIAGNOSTIC_SELF_TEST,
    BSP_DISPLAY_DIAGNOSTIC_RAW_DPI,
} bsp_display_diagnostic_mode_t;
/* The same physical port shares a BSP owner with the normal firmware. Handles are only loaned for use in maintenance implementations.
 * During creation, it returns busy; refusal to create after existing displays or recycling has failed. If it fails, the output handle is not published.
 * The "release" parameter is only applicable to diagnostic instances, and it requires the caller to have stopped submitting and confirmed the completion of DMA.
 * Do not disable the ports for the normal UI. If the deletion fails, retain the remaining resources and refuse retries until a restart. */
esp_err_t bsp_display_new_diagnostic(const bsp_display_config_t *config,
    bsp_display_diagnostic_mode_t mode, bsp_lcd_handles_t *handles);
esp_err_t bsp_display_release_diagnostic(void);
#ifdef __cplusplus
}
#endif
