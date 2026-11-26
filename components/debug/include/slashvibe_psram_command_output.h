#pragma once

#include "esp_err.h"
#include "slashvibe_psram_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_psram_command_set_stage(const slashvibe_psram_command_io_t *io,
                                       void *user_ctx,
                                       const char *stage);
esp_err_t slashvibe_psram_command_emit_status(const slashvibe_psram_command_ops_t *ops,
                                              const slashvibe_psram_command_io_t *io,
                                              void *user_ctx);
esp_err_t slashvibe_psram_command_emit_init_result(
    const slashvibe_psram_command_ops_t *ops,
    const slashvibe_psram_command_io_t *io,
    void *user_ctx,
    esp_err_t ret);
esp_err_t slashvibe_psram_command_unknown(const char *arg,
                                          const slashvibe_psram_command_io_t *io,
                                          void *user_ctx);

#ifdef __cplusplus
}
#endif
