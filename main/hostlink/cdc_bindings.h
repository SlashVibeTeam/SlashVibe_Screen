#pragma once
#include "esp_err.h"
#include "sv_hostlink_app_config.h"
esp_err_t sv_hostlink_cdc_start(void);

esp_err_t sv_hostlink_cdc_prepare(sv_hostlink_app_config_t config);
