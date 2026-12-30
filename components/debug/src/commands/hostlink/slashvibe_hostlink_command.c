#include "slashvibe_hostlink_command.h"

#include <string.h>
#include <stdio.h>
#include <inttypes.h>
#include "slashvibe_hostlink_command_output.h"

esp_err_t slashvibe_hostlink_command_handle(const char *arg,
                                            const slashvibe_hostlink_command_io_t *io,
                                            const slashvibe_hostlink_command_ops_t *ops,
                                            void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strcmp(arg, "LINK") == 0 || strcmp(arg, "JOYSTICK") == 0 || strcmp(arg, "PIPE") == 0) {
        if(!ops || !ops->read_runtime_stats || !io || !io->emit) return ESP_ERR_INVALID_ARG;
        slashvibe_hostlink_runtime_stats_t stats;
        ops->read_runtime_stats(&stats);
        slashvibe_hostlink_command_emit_details(arg, &stats, io, user_ctx);
        return ESP_OK;
    }
    if(strcmp(arg, "DEVICE_STATUS") == 0) {
        sv_hostlink_device_metrics_t status;
        if(!ops || !ops->read_device_status || !io || !io->emit) return ESP_ERR_INVALID_ARG;
        if(!ops->read_device_status(&status)) {
            io->emit("SVDBG:HOSTLINK DEVICE_STATUS unavailable", user_ctx);
            return ESP_ERR_INVALID_STATE;
        }
        char line[320];
        snprintf(line, sizeof(line),
                 "SVDBG:HOSTLINK DEVICE_STATUS fps10=%" PRIu32 " free_heap_bytes=%" PRIu32
                 " last_snapshot_sequence=%" PRIu64 " frame_drop_count=%" PRIu32
                 " decode_error_count=%" PRIu32 " uptime_seconds=%" PRIu32
                 " avg_ms10=%" PRIu32 " max_ms10=%" PRIu32 " low10=%" PRIu32,
                 status.fps10, status.free_heap_bytes, status.last_snapshot_sequence,
                 status.frame_drop_count, status.decode_error_count, status.uptime_seconds,
                 status.avg_ms10, status.max_ms10, status.low10);
        io->emit(line, user_ctx);
        return ESP_OK;
    }
    if(strcmp(arg, "AUDIO_DIAGNOSTICS") == 0) {
        sv_uac_diagnostics_t audio = {0};
        if(!ops || !ops->read_uac || !io || !io->emit) return ESP_ERR_INVALID_ARG;
        if(!ops->read_uac(&audio)) {
            io->emit("SVDBG:HOSTLINK AUDIO_DIAGNOSTICS unavailable", user_ctx);
            return ESP_ERR_INVALID_STATE;
        }
        char line[512];
        int length = snprintf(line, sizeof(line),
                 "SVDBG:HOSTLINK AUDIO_DIAGNOSTICS streaming=%u i2s_frames=%" PRIu32
                 " underflows=%" PRIu32 " discontinuities=%" PRIu32
                 " mic_queued_empty=%" PRIu32 " mic_rejected=%" PRIu32
                 " mic_complete_empty=%" PRIu32 " mic_failed=%" PRIu32
                 " mic_data_packets=%" PRIu32 " i2s_rx_queue_overflows=%" PRIu32
                 " mic_zero_samples=%" PRIu32 " mic_short_reads=%" PRIu32
                 " spk_failed=%" PRIu32 " spk_empty=%" PRIu32
                 " spk_rearm_failed=%" PRIu32 " spk_overwritten_frames=%" PRIu32
                 " spk_expand=%" PRIu32 " spk_shrink=%" PRIu32 " mic_muted=%u",
                 (unsigned)audio.streaming, audio.frames, audio.underflows, audio.discontinuities,
                 audio.mic_queued_empty, audio.mic_rejected, audio.mic_complete_empty,
                 audio.mic_failed, audio.mic_data_packets, audio.i2s_rx_queue_overflows,
                 audio.mic_zero_samples, audio.mic_short_reads, audio.spk_failed, audio.spk_empty,
                 audio.spk_rearm_failed, audio.spk_overwritten_frames,
                 audio.spk_expand, audio.spk_shrink, (unsigned)audio.mic_muted);
        if (length < 0 || (size_t)length >= sizeof(line)) {
            io->emit("SVDBG:HOSTLINK AUDIO_DIAGNOSTICS unavailable", user_ctx);
            return ESP_ERR_INVALID_SIZE;
        }
        io->emit(line, user_ctx);
        return ESP_OK;
    }
    if(strcmp(arg, "STATUS") == 0) {
        if(ops == NULL || ops->capture_health == NULL) return ESP_ERR_INVALID_ARG;
        sv_hostlink_diagnostic_snapshot_t snapshot = {0};
        if(!ops->capture_health(&snapshot, 25U, user_ctx)) {
            if(io != NULL && io->emit != NULL)
                io->emit("SVDBG:HOSTLINK STATUS status=Busy", user_ctx);
            return ESP_ERR_TIMEOUT;
        }
        slashvibe_hostlink_command_emit_status(snapshot.status, &snapshot.tasks,
                                                 &snapshot.stats, io, user_ctx);
        return ESP_OK;
    }

    return slashvibe_hostlink_command_unknown(arg, io, user_ctx);
}
