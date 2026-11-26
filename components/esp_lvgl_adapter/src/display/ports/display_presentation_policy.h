#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "esp_lv_adapter_display.h"

static inline esp_err_t display_presentation_policy_check(
    esp_lv_adapter_panel_interface_t interface,
    esp_lv_adapter_tear_avoid_mode_t mode,
    bool uses_frame_buf_complete_callback)
{
    if(interface != ESP_LV_ADAPTER_PANEL_IF_MIPI_DSI ||
       uses_frame_buf_complete_callback) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    return mode == ESP_LV_ADAPTER_TEAR_AVOID_MODE_TRIPLE_PARTIAL ||
           mode == ESP_LV_ADAPTER_TEAR_AVOID_MODE_DOUBLE_PARTIAL
        ? ESP_OK
        : ESP_ERR_NOT_SUPPORTED;
}
