#include "slashvibe_aurora_command_scalar.h"

#include "slashvibe_command_parse.h"

esp_err_t slashvibe_aurora_command_handle_float(const char *value,
                                                slashvibe_aurora_command_float_cb_t set,
                                                void *user_ctx)
{
    float parsed = 0.0f;
    if(set == NULL || !slashvibe_command_parse_float(value, &parsed)) {
        return ESP_ERR_INVALID_ARG;
    }

    set(parsed, user_ctx);
    return ESP_OK;
}

esp_err_t slashvibe_aurora_command_handle_float_range(
    const char *value,
    slashvibe_aurora_command_float_cb_t set,
    float min_value,
    float max_value,
    void *user_ctx)
{
    float parsed = 0.0f;
    if(set == NULL ||
       !slashvibe_command_parse_float(value, &parsed) ||
       parsed < min_value ||
       parsed > max_value) {
        return ESP_ERR_INVALID_ARG;
    }

    set(parsed, user_ctx);
    return ESP_OK;
}
