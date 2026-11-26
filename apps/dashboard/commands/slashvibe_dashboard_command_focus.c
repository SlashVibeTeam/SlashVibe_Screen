#include "slashvibe_dashboard_command_focus.h"

#include "slashvibe_dashboard_command_focus_value.h"

esp_err_t slashvibe_dashboard_command_handle_focus(const char *value,
                                                   const slashvibe_dashboard_command_ops_t *ops,
                                                   void *user_ctx)
{
    slashvibe_dashboard_focus_value_t focus_value = {0};
    if(!slashvibe_dashboard_command_parse_focus_value(value, &focus_value)) {
        return ESP_ERR_INVALID_ARG;
    }

    if(focus_value.action == SLASHVIBE_DASHBOARD_FOCUS_NEXT) {
        ops->focus_next(user_ctx);
    } else if(focus_value.action == SLASHVIBE_DASHBOARD_FOCUS_PREV) {
        ops->focus_prev(user_ctx);
    } else if(focus_value.action == SLASHVIBE_DASHBOARD_FOCUS_SET) {
        ops->focus_set(focus_value.index, user_ctx);
    } else {
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}
