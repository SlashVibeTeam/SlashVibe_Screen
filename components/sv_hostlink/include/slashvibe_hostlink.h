#pragma once
#include "sv_hostlink_diagnostics.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "slashvibe_hostlink_types.h"
#include "sv_hostlink_receiver.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_HOST_DISPLAY_ASLEEP = 0,
    SLASHVIBE_HOST_DISPLAY_AWAKE = 1,
    SLASHVIBE_HOST_DISPLAY_UNKNOWN = 255,
} slashvibe_host_display_state_t;

typedef struct {
    slashvibe_host_display_state_t state;
    uint64_t session_id;
    uint32_t session_generation;
    uint32_t changed_ms;
} slashvibe_host_display_state_snapshot_t;

bool slashvibe_hostlink_get_host_display_state(slashvibe_host_display_state_snapshot_t *out);

/* Operating system of the bound host, from 0x2B host-platform-v1. */
typedef enum {
    SLASHVIBE_HOST_PLATFORM_UNSPECIFIED = 0,
    SLASHVIBE_HOST_PLATFORM_MACOS = 1,
    SLASHVIBE_HOST_PLATFORM_WINDOWS = 2,
} slashvibe_host_platform_t;

/* UNSPECIFIED until the current session reports its platform. */
slashvibe_host_platform_t slashvibe_hostlink_get_host_platform(void);

void slashvibe_hostlink_init(sv_hostlink_app_config_t config);
void slashvibe_hostlink_cdc_disconnected(void);
void slashvibe_hostlink_cdc_timed_out(void);
void slashvibe_hostlink_cdc_set_suspended(bool suspended);
void slashvibe_hostlink_device_frame(const uint8_t *body, size_t size);
/* Atomically anchor and capture a global task. Reader must not re-enter HostLink. */
bool slashvibe_hostlink_select_projection_focus(uint64_t task_id, const sv_task_read_state_t *reading,
    slashvibe_hostlink_cards_reader_t reader, void *reader_ctx);
slashvibe_hostlink_focus_shift_result_t
slashvibe_hostlink_shift_projection_focus(uint64_t current_task_id,
                                          int8_t direction,
                                          uint64_t *out_target_task_id);
bool slashvibe_hostlink_read_device_status(sv_hostlink_device_metrics_t *out);
void slashvibe_hostlink_get_runtime_stats(slashvibe_hostlink_runtime_stats_t *out);
bool slashvibe_hostlink_capture_health(slashvibe_cards_state_t *cards,
                                      slashvibe_hostlink_status_t *status,
                                      slashvibe_hostlink_runtime_stats_t *stats,
                                      uint32_t timeout_ms);
void slashvibe_hostlink_note_ui_pipeline(uint32_t capture_us, uint32_t apply_us);

/* A bounded read diagnostic scalar; no task pool or text cache is allocated, and failed results are not published. */
bool slashvibe_hostlink_capture_diagnostics(sv_hostlink_diagnostic_snapshot_t *out,
                                           uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
