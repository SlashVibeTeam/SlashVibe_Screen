#include "slashvibe_aurora_command_surface.h"

#include "slashvibe_command_parse.h"

esp_err_t slashvibe_aurora_command_handle_surface(const char *value,
                                                  slashvibe_aurora_command_surface_cb_t set,
                                                  void *user_ctx)
{
    if(set == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if(slashvibe_command_token_equals(value, "LIGHT")) {
        set(SLASHVIBE_AURORA_SURFACE_LIGHT, user_ctx);
        return ESP_OK;
    }

    if(slashvibe_command_token_equals(value, "DARK")) {
        set(SLASHVIBE_AURORA_SURFACE_DARK, user_ctx);
        return ESP_OK;
    }

    return ESP_ERR_INVALID_ARG;
}
