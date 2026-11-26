#include "slashvibe_debug_command_ui.h"
#include "slashvibe_ui_command.h"
#include "slashvibe_input_command_runtime.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#if CONFIG_SLASHVIBE_DRAW_PROBE_ENABLE
#include "slashvibe_parallel_draw.h"
#endif

#include <stdio.h>
#include <string.h>

#include "slashvibe_action_input_port.h"
#include "slashvibe_debug_command_output.h"

static esp_err_t emit_input_status(const sv_dashboard_debug_io_t *io,
                                   void *user_ctx)
{
    slashvibe_action_input_port_snapshot_t snapshot;
    slashvibe_action_input_port_snapshot(&snapshot);
    char line[256];
    snprintf(line, sizeof(line),
             "SVDBG:UI INPUT ready=%u depth=%lu submitted=%lu consumed=%lu "
             "not_ready=%lu full=%lu stale=%lu resets=%lu last_in=%u last_out=%u",
             snapshot.ui_ready ? 1U : 0U,
             (unsigned long)snapshot.depth,
             (unsigned long)snapshot.submitted,
             (unsigned long)snapshot.consumed,
             (unsigned long)snapshot.rejected_not_ready,
             (unsigned long)snapshot.rejected_full,
             (unsigned long)snapshot.discarded_stale,
             (unsigned long)snapshot.reset_count,
             (unsigned)snapshot.last_submitted,
             (unsigned)snapshot.last_consumed);
    if(io != NULL && io->ui != NULL && io->ui->emit != NULL) {
        io->ui->emit(line, user_ctx);
    }
    return ESP_OK;
}

esp_err_t slashvibe_debug_command_handle_ui(const char *cmd,
                                            const sv_dashboard_debug_io_t *io,
                                            const sv_dashboard_debug_ops_t *ops,
                                            void *user_ctx)
{
#if CONFIG_SLASHVIBE_DRAW_PROBE_ENABLE
    if(cmd != NULL && strcmp(cmd, "UI DRAW") == 0) {
        char line[448];
        sv_parallel_draw_format(line, sizeof(line));
        if(io != NULL && io->ui != NULL && io->ui->emit != NULL) io->ui->emit(line, user_ctx);
        return ESP_OK;
    }
#endif
    if(cmd != NULL && strcmp(cmd, "UI INPUT") == 0) {
        return emit_input_status(io, user_ctx);
    }
    if(cmd != NULL && strcmp(cmd, "UI MOTION") == 0) {
        return slashvibe_input_command_runtime_submit_motion(io != NULL ? io->ui : NULL);
    }
    const char *arg = (cmd == NULL || strcmp(cmd, "UI") == 0) ? "STATUS" : cmd + 3;
    esp_err_t ret = slashvibe_ui_command_handle(arg,
                                                io != NULL ? io->ui : NULL,
                                                ops != NULL ? ops->ui : NULL,
                                                user_ctx);
    /* For the multiple lines of results in the LIST and failure feedback, they are all bound to the same USB connection. */
    if(ret != ESP_OK && !slashvibe_input_command_runtime_is_task_list(arg)) {
        slashvibe_debug_command_emit_module_result("UI", ret, io != NULL ? &io->output : NULL, user_ctx);
    }
    return ret;
}
