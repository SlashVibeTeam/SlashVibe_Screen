#pragma once

#include <stdint.h>
#include "esp_err.h"

esp_err_t slashvibe_recovery_usb_start(void);
uint32_t slashvibe_recovery_usb_generation(void);
void slashvibe_recovery_usb_poll(void);
