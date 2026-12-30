#pragma once
#include "slashvibe_hostlink_types.h"

typedef struct {
    sv_hostlink_task_summary_t tasks;
    slashvibe_hostlink_status_t status;
    slashvibe_hostlink_runtime_stats_t stats;
} sv_hostlink_diagnostic_snapshot_t;

typedef struct {
    uint32_t fps10, avg_ms10, max_ms10, low10;
    uint32_t free_heap_bytes, frame_drop_count, decode_error_count, uptime_seconds;
    uint64_t last_snapshot_sequence;
} sv_hostlink_device_metrics_t;

typedef struct {
    uint32_t frames, underflows, discontinuities;
    uint32_t mic_queued_empty, mic_rejected, mic_complete_empty, mic_failed, mic_data_packets;
    uint32_t i2s_rx_queue_overflows, mic_zero_samples, mic_short_reads;
    uint32_t spk_failed, spk_empty, spk_rearm_failed, spk_overwritten_frames;
    uint32_t spk_expand, spk_shrink;
    bool streaming;
    bool mic_muted; /* SV Mic master mute set by the host */
} sv_uac_diagnostics_t;
