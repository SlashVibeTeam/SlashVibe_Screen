#include "slashvibe_debug_command_dispatch.h"

#include <stddef.h>
#include <string.h>

static esp_err_t execute(sv_debug_command_kind_t kind, const char *command,
                         const slashvibe_debug_command_io_t *io,
                         const slashvibe_debug_command_ops_t *ops, void *context)
{
    if(ops != NULL && ops->execute != NULL) {
        return ops->execute(kind, command, io, context);
    }
    if(io != NULL && io->emit != NULL) {
        io->emit(kind == SV_DEBUG_APPLICATION
                     ? "SVDBG:UNSUPPORTED application UI command"
                     : "SVDBG:UNSUPPORTED command handler", context);
    }
    return ESP_ERR_NOT_SUPPORTED;
}

bool slashvibe_debug_command_dispatch(const char *cmd,
                                      const slashvibe_debug_command_io_t *io,
                                      const slashvibe_debug_command_ops_t *ops,
                                      void *user_ctx,
                                      esp_err_t *out_ret)
{
    if(cmd == NULL || out_ret == NULL) {
        return false;
    }

    if(strcmp(cmd, "ID") == 0 || strcmp(cmd, "STATUS") == 0 || strncmp(cmd, "STATUS ", 7) == 0 || strcmp(cmd, "HEALTH") == 0) {
        *out_ret = execute(SV_DEBUG_DEVICE, cmd, io, ops, user_ctx);
        return true;
    }
    if(strncmp(cmd, "HOSTLINK ", 9) == 0) {
        *out_ret = execute(SV_DEBUG_HOSTLINK, cmd + 9, io, ops, user_ctx);
        return true;
    }
    if(strcmp(cmd, "BOOT") == 0 || strncmp(cmd, "BOOT ", 5) == 0) {
        *out_ret = execute(SV_DEBUG_BOOT, cmd, io, ops, user_ctx);
        return true;
    }
    if(strcmp(cmd, "BEEP") == 0) {
        *out_ret = execute(SV_DEBUG_BEEP, cmd, io, ops, user_ctx);
        return true;
    }
    if(strncmp(cmd, "HALL ", 5) == 0) {
        *out_ret = execute(SV_DEBUG_HALL, cmd + 5, io, ops, user_ctx);
        return true;
    }
    if(strcmp(cmd, "LED") == 0 || strncmp(cmd, "LED ", 4) == 0) {
        *out_ret = execute(SV_DEBUG_LED, cmd[3] == ' ' ? cmd + 4 : "", io, ops, user_ctx);
        return true;
    }
    if(strncmp(cmd, "TXUSB ", 6) == 0) {
        *out_ret = execute(SV_DEBUG_TXUSB, cmd + 6, io, ops, user_ctx);
        return true;
    }
    if(strncmp(cmd, "KEY ", 4) == 0 || strcmp(cmd, "UI") == 0 || strncmp(cmd, "UI ", 3) == 0) {
        *out_ret = execute(SV_DEBUG_APPLICATION, cmd, io, ops, user_ctx);
        return true;
    }
    if((io == NULL || (ops != NULL && ops->aurora_enabled)) &&
       (strcmp(cmd, "AURORA") == 0 || strcmp(cmd, "AURORA HELP") == 0 || strncmp(cmd, "AURORA ", 7) == 0)) {
        *out_ret = execute(SV_DEBUG_AURORA, cmd, io, ops, user_ctx);
        return true;
    }
    if(strncmp(cmd, "PSRAM ", 6) == 0) {
        *out_ret = execute(SV_DEBUG_PSRAM, cmd + 6, io, ops, user_ctx);
        return true;
    }
    if(strncmp(cmd, "MAIN ", 5) == 0) {
        *out_ret = execute(SV_DEBUG_MAIN, cmd + 5, io, ops, user_ctx);
        return true;
    }
    if(strncmp(cmd, "LCD ", 4) == 0) {
        *out_ret = execute(SV_DEBUG_LCD, cmd + 4, io, ops, user_ctx);
        return true;
    }
    if(strncmp(cmd, "BLEND ", 6) == 0) {
        *out_ret = execute(SV_DEBUG_BLEND, cmd + 6, io, ops, user_ctx);
        return true;
    }
    if(strncmp(cmd, "FADE ", 5) == 0) {
        *out_ret = execute(SV_DEBUG_FADE, cmd + 5, io, ops, user_ctx);
        return true;
    }
    if(strcmp(cmd, "RESTART") == 0) {
        *out_ret = execute(SV_DEBUG_RESTART, cmd, io, ops, user_ctx);
        return true;
    }
    if(strcmp(cmd, "HELP") == 0) {
        *out_ret = execute(SV_DEBUG_HELP, cmd, io, ops, user_ctx);
        return true;
    }

    return false;
}
