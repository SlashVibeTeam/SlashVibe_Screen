#include "slashvibe_debug_command.h"

#include "slashvibe_debug_command_dispatch.h"
#include "slashvibe_debug_command_input.h"
#include "slashvibe_debug_command_output.h"

esp_err_t slashvibe_debug_command_handle(const char *line,
                                         const slashvibe_debug_command_io_t *io,
                                         const slashvibe_debug_command_ops_t *ops,
                                         void *user_ctx)
{
    const char *cmd = slashvibe_debug_command_input_normalize(line);
    esp_err_t ret = ESP_OK;
    if(slashvibe_debug_command_dispatch(cmd, io, ops, user_ctx, &ret)) {
        return ret;
    }

    return slashvibe_debug_command_unknown(cmd, io, user_ctx);
}
