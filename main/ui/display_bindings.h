#pragma once
#include "esp_err.h"
#include "lvgl.h"

/* Only the communication, maintenance, and application entries for the current firmware are included; no display status is provided. */
esp_err_t sv_display_platform_start(lv_display_t *display);
