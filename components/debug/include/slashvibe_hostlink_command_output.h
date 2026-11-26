#pragma once

#include "esp_err.h"
#include "slashvibe_hostlink_command.h"

#ifdef __cplusplus
extern "C" {
#endif

void slashvibe_hostlink_command_emit_status(
    slashvibe_hostlink_status_t status,
    const sv_hostlink_task_summary_t *cards,
    const slashvibe_hostlink_runtime_stats_t *runtime_stats,
    const slashvibe_hostlink_command_io_t *io,
    void *user_ctx);
void slashvibe_hostlink_command_emit_details(
    const char *section,
    const slashvibe_hostlink_runtime_stats_t *runtime_stats,
    const slashvibe_hostlink_command_io_t *io, void *user_ctx);
esp_err_t slashvibe_hostlink_command_unknown(
    const char *arg,
    const slashvibe_hostlink_command_io_t *io,
    void *user_ctx);

#ifdef __cplusplus
}
#endif
