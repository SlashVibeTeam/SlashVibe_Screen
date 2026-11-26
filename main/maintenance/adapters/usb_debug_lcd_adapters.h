#pragma once

#include "slashvibe_lcd_gpio_command.h"
#include "slashvibe_lcd_runtime_command.h"
#include "slashvibe_lcd_spi_command.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const slashvibe_lcd_gpio_command_io_t usb_debug_lcd_gpio_io;
extern const slashvibe_lcd_gpio_command_ops_t usb_debug_lcd_gpio_ops;
extern const slashvibe_lcd_spi_command_io_t usb_debug_lcd_spi_io;
extern const slashvibe_lcd_spi_command_ops_t usb_debug_lcd_spi_ops;
extern const slashvibe_lcd_runtime_command_io_t usb_debug_lcd_runtime_io;
extern const slashvibe_lcd_runtime_command_ops_t usb_debug_lcd_runtime_ops;

#ifdef __cplusplus
}
#endif
