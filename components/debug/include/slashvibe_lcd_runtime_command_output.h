#pragma once

#include "esp_err.h"
#include "slashvibe_lcd_runtime_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_lcd_runtime_command_emit(const slashvibe_lcd_runtime_command_io_t *io,
                                        void *user_ctx,
                                        const char *line);
esp_err_t slashvibe_lcd_runtime_command_unknown(const char *arg,
                                                const slashvibe_lcd_runtime_command_io_t *io,
                                                void *user_ctx);
esp_err_t slashvibe_lcd_runtime_command_emit_ret(const char *name,
                                                 const char *value,
                                                 esp_err_t ret,
                                                 const slashvibe_lcd_runtime_command_io_t *io,
                                                 void *user_ctx);
esp_err_t slashvibe_lcd_runtime_command_emit_pins(
    slashvibe_lcd_runtime_command_format_cb_t format,
    const slashvibe_lcd_runtime_command_io_t *io,
    void *user_ctx);

#ifdef __cplusplus
}
#endif
