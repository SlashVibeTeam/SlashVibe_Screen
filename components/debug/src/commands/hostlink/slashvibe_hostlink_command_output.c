#include "slashvibe_hostlink_command_output.h"

#include <stdio.h>
#include <string.h>

static void hostlink_command_emit(const slashvibe_hostlink_command_io_t *io,
                                  void *user_ctx,
                                  const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

void slashvibe_hostlink_command_emit_status(
    slashvibe_hostlink_status_t status,
    const sv_hostlink_task_summary_t *cards,
    const slashvibe_hostlink_runtime_stats_t *runtime_stats,
    const slashvibe_hostlink_command_io_t *io,
    void *user_ctx)
{
    char line[512];
    snprintf(line,
             sizeof(line),
             "SVDBG:HOSTLINK STATUS status=%s(%d) has=%d count=%u selected=%u seq=%llu reply_bytes=%u reply_limit=%u protocol_ready=%u projection_ready=%u pool_stale=%u session_generation=%lu usb_suspended=%u",
             slashvibe_hostlink_status_name(status),
             (int)status,
             cards->has_cards ? 1 : 0,
             (unsigned)cards->count,
             (unsigned)cards->selected_index,
             (unsigned long long)cards->snapshot_sequence,
             (unsigned)cards->selected_reply_bytes,
             (unsigned)SV_REPLY_TEXT_MAX,
             runtime_stats != NULL && runtime_stats->protocol_ready ? 1U : 0U,
             runtime_stats != NULL && runtime_stats->projection_ready ? 1U : 0U,
             runtime_stats != NULL && runtime_stats->pool_stale ? 1U : 0U,
             runtime_stats != NULL ? (unsigned long)runtime_stats->session_generation : 0UL,
             runtime_stats != NULL && runtime_stats->usb_suspended ? 1U : 0U);
    hostlink_command_emit(io, user_ctx, line);

}

void slashvibe_hostlink_command_emit_details(
    const char *section,
    const slashvibe_hostlink_runtime_stats_t *runtime_stats,
    const slashvibe_hostlink_command_io_t *io, void *user_ctx)
{
    if(section == NULL || runtime_stats == NULL) return;
    char line[512];
    if(strcmp(section, "LINK") == 0) {
        snprintf(line,
                 sizeof(line),
                 "SVDBG:HOSTLINK LINK lines=%lu reports=%lu parse_err=%lu crc_err=%lu invalid=%lu ignored=%lu snapshot_frames=%lu snapshot_ok=%lu snapshot_parse_err=%lu snapshot_invalid=%lu snapshot_too_large=%lu interaction_drop=%lu last_report_seq=%u last_opcode=0x%02x last_snapshot_seq=%llu last_rx_ms=%lu last_snapshot_ms=%lu last_error_ms=%lu",
                 (unsigned long)runtime_stats->line_count,
                 (unsigned long)runtime_stats->report_count,
                 (unsigned long)runtime_stats->parse_error_count,
                 (unsigned long)runtime_stats->crc_error_count,
                 (unsigned long)runtime_stats->invalid_report_count,
                 (unsigned long)runtime_stats->ignored_opcode_count,
                 (unsigned long)runtime_stats->snapshot_frame_count,
                 (unsigned long)runtime_stats->snapshot_complete_count,
                 (unsigned long)runtime_stats->snapshot_parse_error_count,
                 (unsigned long)runtime_stats->snapshot_invalid_frame_count,
                 (unsigned long)runtime_stats->snapshot_too_large_count,
                 (unsigned long)runtime_stats->interaction_drop_count,
                 (unsigned)runtime_stats->last_report_sequence,
                 (unsigned)runtime_stats->last_opcode,
                 (unsigned long long)runtime_stats->last_snapshot_sequence,
                 (unsigned long)runtime_stats->last_rx_ms,
                 (unsigned long)runtime_stats->last_snapshot_ms,
                 (unsigned long)runtime_stats->last_error_ms);
        hostlink_command_emit(io, user_ctx, line);

    }
    if(strcmp(section, "JOYSTICK") == 0) {
        snprintf(line, sizeof(line),
                 "SVDBG:HOSTLINK JOYSTICK admitted=%lu rejected=%lu acked=%lu faults=%lu pending=%u faulted=%u",
                 (unsigned long)runtime_stats->joystick_admitted_count,
                 (unsigned long)runtime_stats->joystick_rejected_count,
                 (unsigned long)runtime_stats->joystick_acked_count,
                 (unsigned long)runtime_stats->joystick_fault_count,
                 (unsigned)runtime_stats->joystick_pending_count,
                 runtime_stats->joystick_faulted ? 1U : 0U);
        hostlink_command_emit(io, user_ctx, line);

    }
    if(strcmp(section, "PIPE") == 0) {
        snprintf(line,
                 sizeof(line),
                 "SVDBG:HOSTLINK PIPE snap_lock=%lu snap_lock_timeout=%lu snap_wait_total_ms=%lu snap_wait_max_ms=%lu snap_hold_total_ms=%lu snap_hold_max_ms=%lu ui_sync=%lu ui_capture_total_us=%llu ui_capture_max_us=%lu ui_apply_total_us=%llu ui_apply_max_us=%lu",
                 (unsigned long)runtime_stats->snapshot_lock_count,
                 (unsigned long)runtime_stats->snapshot_lock_timeout_count,
                 (unsigned long)runtime_stats->snapshot_lock_wait_total_ms,
                 (unsigned long)runtime_stats->snapshot_lock_wait_max_ms,
                 (unsigned long)runtime_stats->snapshot_lock_hold_total_ms,
                 (unsigned long)runtime_stats->snapshot_lock_hold_max_ms,
                 (unsigned long)runtime_stats->ui_sync_count,
                 (unsigned long long)runtime_stats->ui_capture_total_us,
                 (unsigned long)runtime_stats->ui_capture_max_us,
                 (unsigned long long)runtime_stats->ui_apply_total_us,
                 (unsigned long)runtime_stats->ui_apply_max_us);
        if(io != NULL && io->format_pipeline_extension != NULL) {
            size_t used = strlen(line);
            io->format_pipeline_extension(line + used, sizeof(line) - used);
        }
        hostlink_command_emit(io, user_ctx, line);
    }
}

esp_err_t slashvibe_hostlink_command_unknown(
    const char *arg,
    const slashvibe_hostlink_command_io_t *io,
    void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN HOSTLINK %s", arg);
    hostlink_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
