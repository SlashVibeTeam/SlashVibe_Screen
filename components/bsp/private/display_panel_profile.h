#pragma once
#include <stdint.h>
#include "esp_lcd_st7701.h"
const st7701_lcd_init_cmd_t *bsp_display_panel_commands(uint8_t variant, uint16_t *count);
