#ifndef SLASHVIBE_BOARD_BOOT_H
#define SLASHVIBE_BOARD_BOOT_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

void sv_board_boot_run_minimal_gpio_heartbeat(void);
void sv_board_boot_run_startup_diagnostics(void);
void sv_board_boot_prepare_main_lcd_for_runtime(void);
esp_err_t sv_board_boot_main_lcd_backlight_set(bool on);
uint8_t sv_board_boot_main_lcd_backlight_show_boot(uint8_t target_percent);
void sv_board_boot_main_lcd_backlight_fade_from(uint8_t start_percent,
                                                uint8_t target_percent);

#endif
