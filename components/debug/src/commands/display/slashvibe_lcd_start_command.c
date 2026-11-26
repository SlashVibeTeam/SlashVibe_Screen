#include "slashvibe_lcd_start_command.h"

#include <string.h>

#include "slashvibe_lcd_start_command_output.h"

esp_err_t slashvibe_lcd_start_command_handle(const char *arg,
                                             const slashvibe_lcd_start_command_io_t *io,
                                             const slashvibe_lcd_start_command_ops_t *ops,
                                             void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strcmp(arg, "START") != 0) {
        return slashvibe_lcd_start_command_unknown(arg, io, user_ctx);
    }

    if(ops == NULL || ops->queue_start == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if(ops->is_started != NULL && ops->is_started(user_ctx)) {
        slashvibe_lcd_start_command_emit_already(io, user_ctx);
        return ESP_OK;
    }

    if(ops->start_busy != NULL && ops->start_busy(user_ctx)) {
        slashvibe_lcd_start_command_emit_busy(io, user_ctx);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t ret = ops->queue_start(user_ctx);
    if(ret == ESP_OK) {
        slashvibe_lcd_start_command_emit_queued(io, user_ctx);
        return ESP_OK;
    }

    if(ret == ESP_ERR_NO_MEM) {
        slashvibe_lcd_start_command_emit_no_mem(io, user_ctx);
        return ret;
    }

    slashvibe_lcd_start_command_emit_result(io, user_ctx, ret);
    return ret;
}
