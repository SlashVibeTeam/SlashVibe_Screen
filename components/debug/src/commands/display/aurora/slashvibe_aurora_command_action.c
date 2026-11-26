#include "slashvibe_aurora_command_action.h"

esp_err_t slashvibe_aurora_command_handle_void(slashvibe_aurora_command_void_cb_t run,
                                               void *user_ctx)
{
    if(run == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    run(user_ctx);
    return ESP_OK;
}
