#include "slashvibe_psram_command.h"

#include <string.h>

#include "slashvibe_psram_command_output.h"

esp_err_t slashvibe_psram_command_handle(const char *arg,
                                         const slashvibe_psram_command_io_t *io,
                                         const slashvibe_psram_command_ops_t *ops,
                                         void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strcmp(arg, "STATUS") == 0) {
        return slashvibe_psram_command_emit_status(ops, io, user_ctx);
    }

    if(strcmp(arg, "INIT") == 0) {
        if(ops == NULL || ops->init == NULL || ops->format_status == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        slashvibe_psram_command_set_stage(io, user_ctx, "PSRAM: init requested");
        esp_err_t ret = ops->init(user_ctx);
        (void)slashvibe_psram_command_emit_init_result(ops, io, user_ctx, ret);
        slashvibe_psram_command_set_stage(io,
                                          user_ctx,
                                          ret == ESP_OK ? "PSRAM: init ok" : "PSRAM: init failed");
        return ESP_OK;
    }

    return slashvibe_psram_command_unknown(arg, io, user_ctx);
}
