#include "slashvibe_ui_command.h"

#include <stdbool.h>

#include "slashvibe_command_parse.h"
#include "slashvibe_input_command_runtime.h"
#include "slashvibe_ui_command_dashboard.h"
#include "slashvibe_ui_command_input.h"

static bool slashvibe_ui_command_requires_display_lock(const char *token_arg)
{
    /* Unlike read-only probes, tile configuration mutates LVGL display state. */
    if(slashvibe_command_prefixed_value(token_arg, "DEBUG TILES ") != NULL) return true;
    if(slashvibe_command_prefixed_value(token_arg, "DEBUG COLUMNS ") != NULL) return true;
    return !(slashvibe_command_token_equals(token_arg, "DEBUG") ||
             slashvibe_command_prefixed_value(token_arg, "DEBUG ") != NULL);
}

esp_err_t slashvibe_ui_command_handle(const char *arg,
                                      const slashvibe_ui_command_io_t *io,
                                      const slashvibe_ui_command_ops_t *ops,
                                      void *user_ctx)
{
    slashvibe_ui_command_input_t input = slashvibe_ui_command_input_normalize(arg);

    if(slashvibe_command_token_equals(input.token_arg, "HELP")) {
        return slashvibe_ui_command_handle_dashboard(input.command_arg, io, ops, user_ctx);
    }
    if(slashvibe_command_token_equals(input.token_arg, "STATUS")) {
        return slashvibe_input_command_runtime_submit_ui("STATUS", io, ops, user_ctx);
    }
    if(slashvibe_command_token_equals(input.token_arg, "TASK LIST")) {
        return slashvibe_input_command_runtime_submit_ui("TASK LIST", io, ops, user_ctx);
    }

    bool needs_display_lock = slashvibe_ui_command_requires_display_lock(input.token_arg);
    if(needs_display_lock) {
        return slashvibe_input_command_runtime_submit_ui(input.command_arg, io, ops, user_ctx);
    }

    return slashvibe_ui_command_handle_dashboard(input.command_arg, io, ops, user_ctx);
}
