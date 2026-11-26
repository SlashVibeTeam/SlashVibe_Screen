#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t small_spi_lcd_start(void);
bool small_spi_lcd_is_started(void);
void small_spi_lcd_debug_format_pins(char *buf, size_t buf_size);

#ifdef __cplusplus
}
#endif
