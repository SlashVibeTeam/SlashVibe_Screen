#include "slashvibe_aurora_command.h"

#include <stdbool.h>

#include "slashvibe_aurora_command_dispatch.h"
#include "slashvibe_aurora_command_lock.h"
#include "slashvibe_aurora_command_status.h"
#include "slashvibe_command_parse.h"

enum {
    AURORA_COMMAND_LOCK_TIMEOUT_MS = 1000,
};

static bool slashvibe_aurora_command_requires_display_lock(const char *arg)
{
    return slashvibe_command_prefixed_value(arg, "PRESET ") != NULL ||
           slashvibe_command_prefixed_value(arg, "LAYOUT ") != NULL ||
           slashvibe_command_prefixed_value(arg, "SURFACE ") != NULL ||
           slashvibe_command_prefixed_value(arg, "HUE ") != NULL ||
           slashvibe_command_token_equals(arg, "RESET");
}

esp_err_t slashvibe_aurora_command_handle(const char *arg,
                                          const slashvibe_aurora_command_io_t *io,
                                          const slashvibe_aurora_command_ops_t *ops,
                                          void *user_ctx)
{
    if(arg == NULL || *arg == '\0') {
        arg = "STATUS";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(slashvibe_command_token_equals(arg, "HELP")) {
        slashvibe_aurora_command_print_help(io, user_ctx);
        return ESP_OK;
    }

    esp_err_t ret = ESP_OK;
    slashvibe_aurora_command_lock_t lock = {0};
    bool needs_display_lock = slashvibe_aurora_command_requires_display_lock(arg);
    if(needs_display_lock) {
        ret = slashvibe_aurora_command_lock_begin(&lock,
                                                  io,
                                                  AURORA_COMMAND_LOCK_TIMEOUT_MS,
                                                  user_ctx);
        if(ret != ESP_OK) {
            return ret;
        }
    }

    bool print_status = true;
    ret = slashvibe_aurora_command_dispatch_locked(arg, ops, user_ctx, &print_status);

    if(print_status) {
        slashvibe_aurora_command_print_status(ops, user_ctx);
    }

    if(needs_display_lock) {
        slashvibe_aurora_command_lock_end(&lock, io, user_ctx);
    }
    return ret;
}
