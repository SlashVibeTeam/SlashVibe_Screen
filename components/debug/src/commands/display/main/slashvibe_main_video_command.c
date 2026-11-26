#include "slashvibe_main_video_command.h"

#include <string.h>

#include "slashvibe_main_video_command_output.h"
#include "slashvibe_video_mode.h"

esp_err_t slashvibe_main_video_command_handle(const char *arg,
                                              const slashvibe_main_video_command_io_t *io,
                                              const slashvibe_main_video_command_ops_t *ops,
                                              void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strncmp(arg, "VMODE ", 6) == 0) {
        const char *mode = slashvibe_video_mode_normalize(arg + 6);
        if(ops == NULL || ops->set_video_mode == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_video_mode(mode, user_ctx);
        return slashvibe_main_video_command_emit_ret("VMODE", mode, ret, io, user_ctx);
    }
    if(strcmp(arg, "STREAM ON") == 0) {
        if(ops == NULL || ops->set_stream == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_stream(true, user_ctx);
        return slashvibe_main_video_command_emit_ret("STREAM", "ON", ret, io, user_ctx);
    }
    if(strcmp(arg, "STREAM OFF") == 0) {
        if(ops == NULL || ops->set_stream == NULL) return ESP_ERR_INVALID_ARG;
        esp_err_t ret = ops->set_stream(false, user_ctx);
        return slashvibe_main_video_command_emit_ret("STREAM", "OFF", ret, io, user_ctx);
    }

    return slashvibe_main_video_command_unknown(arg, io, user_ctx);
}
