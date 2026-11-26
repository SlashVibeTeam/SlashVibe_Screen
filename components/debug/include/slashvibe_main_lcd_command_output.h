#pragma once

#include "esp_err.h"
#include "slashvibe_main_lcd_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_main_lcd_command_emit(const slashvibe_main_lcd_command_io_t *io,
                                     void *user_ctx,
                                     const char *line);
esp_err_t slashvibe_main_lcd_command_unknown(const char *arg,
                                             const slashvibe_main_lcd_command_io_t *io,
                                             void *user_ctx);
esp_err_t slashvibe_main_lcd_command_emit_status(const char *name,
                                                 slashvibe_main_lcd_command_format_cb_t format,
                                                 const slashvibe_main_lcd_command_io_t *io,
                                                 void *user_ctx);
esp_err_t slashvibe_main_lcd_command_emit_ret(const char *name,
                                              const char *value,
                                              esp_err_t ret,
                                              const slashvibe_main_lcd_command_io_t *io,
                                              void *user_ctx);

#ifdef __cplusplus
}
#endif
