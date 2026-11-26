#pragma once

#include <stddef.h>

#include "esp_err.h"
#include "sv_hostlink_diagnostics.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_hostlink_command_emit_cb_t)(const char *line, void *user_ctx);

typedef struct {
    slashvibe_hostlink_command_emit_cb_t emit;
    void (*format_pipeline_extension)(char *buffer, size_t size);
} slashvibe_hostlink_command_io_t;

typedef struct {
    void (*read_runtime_stats)(slashvibe_hostlink_runtime_stats_t *out);
    bool (*read_device_status)(sv_hostlink_device_metrics_t *out);
    bool (*read_uac)(sv_uac_diagnostics_t *out);
    bool (*capture_health)(sv_hostlink_diagnostic_snapshot_t *out,
                           uint32_t timeout_ms, void *user_ctx);
} slashvibe_hostlink_command_ops_t;

esp_err_t slashvibe_hostlink_command_handle(const char *arg,
                                            const slashvibe_hostlink_command_io_t *io,
                                            const slashvibe_hostlink_command_ops_t *ops,
                                            void *user_ctx);

#ifdef __cplusplus
}
#endif
