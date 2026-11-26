#include "slashvibe_dashboard_command_detail.h"

#include "slashvibe_dashboard_command_detail_value.h"

esp_err_t slashvibe_dashboard_command_handle_detail(const char *value,
                                                    const slashvibe_dashboard_command_ops_t *ops,
                                                    void *user_ctx)
{
    slashvibe_dashboard_detail_action_t action = SLASHVIBE_DASHBOARD_DETAIL_OPEN;
    if(!slashvibe_dashboard_command_parse_detail_value(value, &action)) {
        return ESP_ERR_INVALID_ARG;
    }

    if(action == SLASHVIBE_DASHBOARD_DETAIL_OPEN) {
        ops->open_detail(user_ctx);
    } else if(action == SLASHVIBE_DASHBOARD_DETAIL_CLOSE) {
        ops->set_page(LARGE_DASHBOARD_PAGE_LIST, user_ctx);
    } else {
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}
