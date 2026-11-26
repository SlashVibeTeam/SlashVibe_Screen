#pragma once
#include "esp_err.h"
#include "lvgl.h"

/* Transfer the local OTA health facts to the official system interface without changing the startup order. */
esp_err_t sv_display_lifecycle_configure(lv_display_t *display);
