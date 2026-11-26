#include "slashvibe_aurora_command_choice.h"

#include "slashvibe_command_parse.h"

esp_err_t slashvibe_aurora_command_handle_choice(
    const char *value,
    slashvibe_aurora_command_count_cb_t count,
    slashvibe_aurora_command_dir_cb_t cycle,
    slashvibe_aurora_command_index_cb_t set,
    void *user_ctx)
{
    int index = 0;
    if(slashvibe_command_token_equals(value, "NEXT") && cycle != NULL) {
        cycle(+1, user_ctx);
        return ESP_OK;
    }
    if(slashvibe_command_token_equals(value, "PREV") && cycle != NULL) {
        cycle(-1, user_ctx);
        return ESP_OK;
    }
    if(count != NULL && set != NULL &&
       slashvibe_command_parse_index(value, count(user_ctx), &index)) {
        set(index, user_ctx);
        return ESP_OK;
    }

    return ESP_ERR_INVALID_ARG;
}
