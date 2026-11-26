#pragma once

#include "esp_err.h"
#include "slashvibe_device_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_device_command_emit_id(const slashvibe_device_command_io_t *io,
                                      void *user_ctx,
                                      const slashvibe_device_command_status_t *status);
void slashvibe_device_command_emit_status(sv_device_query_t query,
                                          const slashvibe_device_command_io_t *io,
                                          void *user_ctx,
                                          const slashvibe_device_command_status_t *status);
void slashvibe_device_command_emit_health(const slashvibe_device_command_io_t *io,
                                          void *user_ctx,
                                          const slashvibe_device_command_status_t *status);
esp_err_t slashvibe_device_command_emit_unknown(const slashvibe_device_command_io_t *io,
                                                void *user_ctx,
                                                const char *cmd);

#ifdef __cplusplus
}
#endif
