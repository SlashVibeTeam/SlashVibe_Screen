#include "slashvibe_dashboard_command_scroll.h"

#include "slashvibe_dashboard_command_scroll_value.h"

esp_err_t slashvibe_dashboard_command_handle_scroll(const char *value,
                                                    const slashvibe_dashboard_command_ops_t *ops,
                                                    void *user_ctx)
{
    slashvibe_dashboard_scroll_value_t scroll_value = {0};
    if(!slashvibe_dashboard_command_parse_scroll_value(value, &scroll_value)) {
        return ESP_ERR_INVALID_ARG;
    }

    if(scroll_value.action == SLASHVIBE_DASHBOARD_SCROLL_BY) {
        ops->scroll_by(scroll_value.delta_y, user_ctx);
    } else if(scroll_value.action == SLASHVIBE_DASHBOARD_SCROLL_TOP) {
        ops->scroll_to_top(user_ctx);
    } else if(scroll_value.action == SLASHVIBE_DASHBOARD_SCROLL_BOTTOM) {
        ops->scroll_to_bottom(user_ctx);
    } else {
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}
