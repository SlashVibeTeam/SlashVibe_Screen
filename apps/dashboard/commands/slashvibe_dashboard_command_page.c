#include "slashvibe_dashboard_command_page.h"

#include "slashvibe_command_parse.h"
#include "slashvibe_dashboard_command_page_value.h"

esp_err_t slashvibe_dashboard_command_handle_page(const char *value,
                                                  const slashvibe_dashboard_command_ops_t *ops,
                                                  void *user_ctx)
{
    large_dashboard_page_t page = LARGE_DASHBOARD_PAGE_LIST;
    if(slashvibe_dashboard_command_parse_page_value(value, &page)) {
        ops->set_page(page, user_ctx);
    } else if(slashvibe_command_token_equals(value, "NEXT")) {
        ops->next_page(user_ctx);
    } else if(slashvibe_command_token_equals(value, "PREV") ||
              slashvibe_command_token_equals(value, "PREVIOUS")) {
        ops->prev_page(user_ctx);
    } else {
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}
