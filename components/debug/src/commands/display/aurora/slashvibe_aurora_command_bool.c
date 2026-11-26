#include "slashvibe_aurora_command_bool.h"

#include <stdbool.h>

#include "slashvibe_command_parse.h"

esp_err_t slashvibe_aurora_command_handle_bool(const char *value,
                                               slashvibe_aurora_command_bool_cb_t set,
                                               void *user_ctx)
{
    bool parsed = false;
    if(set == NULL || !slashvibe_command_parse_bool(value, &parsed)) {
        return ESP_ERR_INVALID_ARG;
    }

    set(parsed, user_ctx);
    return ESP_OK;
}
