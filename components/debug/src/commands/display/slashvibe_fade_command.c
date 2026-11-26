#include "slashvibe_fade_command.h"

#include <string.h>

#include "slashvibe_fade_command_output.h"

esp_err_t slashvibe_fade_command_handle(const char *arg,
                                        const slashvibe_fade_command_io_t *io,
                                        const slashvibe_fade_command_ops_t *ops,
                                        void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strcmp(arg, "START") == 0) {
        return slashvibe_fade_command_start(user_ctx, ops != NULL ? ops->start_ppa : NULL, "START PPA", io);
    }
    if(strcmp(arg, "LVGL") == 0 || strcmp(arg, "START LVGL") == 0) {
        return slashvibe_fade_command_start(user_ctx, ops != NULL ? ops->start_lvgl : NULL, "LVGL", io);
    }
    if(strcmp(arg, "FAST") == 0 || strcmp(arg, "START FAST") == 0) {
        return slashvibe_fade_command_start(user_ctx, ops != NULL ? ops->start_fast : NULL, "FAST", io);
    }
    if(strcmp(arg, "PPA") == 0 || strcmp(arg, "FAST PPA") == 0 || strcmp(arg, "START PPA") == 0) {
        return slashvibe_fade_command_start(user_ctx, ops != NULL ? ops->start_ppa : NULL, "PPA", io);
    }
    if(strcmp(arg, "STATUS") == 0) {
        return slashvibe_fade_command_emit_status(ops, user_ctx, io);
    }
    if(strcmp(arg, "SNAPSHOT ON") == 0 || strcmp(arg, "SNAPSHOT ENABLE") == 0) {
        return slashvibe_fade_command_snapshot(ops, user_ctx, io, true);
    }
    if(strcmp(arg, "SNAPSHOT OFF") == 0 || strcmp(arg, "SNAPSHOT DISABLE") == 0) {
        return slashvibe_fade_command_snapshot(ops, user_ctx, io, false);
    }

    return slashvibe_fade_command_unknown(arg, io, user_ctx);
}
