#pragma once
#include "bsp/display_native.h"
/* BSP refers to the internal construction of transactions; the work handle is accessed only after the begin operation is successful. */
esp_err_t bsp_display_port_begin(void);
esp_err_t bsp_display_port_power(void);
esp_err_t bsp_display_port_finish(esp_err_t result, bsp_lcd_handles_t *handles, bool diagnostic);
bool bsp_display_port_idle(void);
esp_lcd_panel_handle_t bsp_display_port_panel(void);
esp_err_t bsp_display_create_vendor(const bsp_display_config_t *config, bsp_lcd_handles_t *work);
