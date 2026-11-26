#include "slashvibe_debug_command_key.h"

#include <string.h>

#include "slashvibe_debug_command_output.h"
#include "slashvibe_input_command_runtime.h"

esp_err_t slashvibe_debug_command_handle_key(const char *arg,
                                             const sv_dashboard_debug_io_t *io,
                                             const sv_dashboard_debug_ops_t *ops,
                                             void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strcmp(arg, "HELP") == 0) {
        return slashvibe_key_command_handle(arg, io != NULL ? io->key : NULL, user_ctx);
    }

    (void)ops;
    esp_err_t ret = slashvibe_input_command_runtime_submit_key(
        arg, io != NULL ? io->key : NULL, user_ctx);
    slashvibe_debug_command_emit_key_result(arg, ret, io != NULL ? &io->output : NULL, user_ctx);
    return ret;
}
