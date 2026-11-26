#include "slashvibe_dashboard_command_dispatch_action.h"

#include <stddef.h>

#include "slashvibe_dashboard_command_debug.h"
#include "slashvibe_dashboard_command_detail.h"
#include "slashvibe_dashboard_command_focus.h"
#include "slashvibe_dashboard_command_page.h"
#include "slashvibe_dashboard_command_scroll.h"
#include "slashvibe_dashboard_command_task.h"

bool slashvibe_dashboard_command_dispatch_action(const slashvibe_dashboard_dispatch_value_t *dispatch_value,
                                                 const slashvibe_dashboard_command_io_t *io,
                                                 const slashvibe_dashboard_command_ops_t *ops,
                                                 void *user_ctx,
                                                 esp_err_t *out_ret,
                                                 bool *out_print_status)
{
    if(dispatch_value == NULL || out_ret == NULL || out_print_status == NULL) {
        return false;
    }

    if(dispatch_value->action == SLASHVIBE_DASHBOARD_DISPATCH_STATUS) {
        *out_ret = ESP_OK;
        *out_print_status = true;
        return true;
    }
    if(dispatch_value->action == SLASHVIBE_DASHBOARD_DISPATCH_PAGE) {
        *out_ret = slashvibe_dashboard_command_handle_page(dispatch_value->value, ops, user_ctx);
        *out_print_status = *out_ret == ESP_OK;
        return true;
    }
    if(dispatch_value->action == SLASHVIBE_DASHBOARD_DISPATCH_SCROLL) {
        *out_ret = slashvibe_dashboard_command_handle_scroll(dispatch_value->value, ops, user_ctx);
        *out_print_status = *out_ret == ESP_OK;
        return true;
    }
    if(dispatch_value->action == SLASHVIBE_DASHBOARD_DISPATCH_FOCUS) {
        *out_ret = slashvibe_dashboard_command_handle_focus(dispatch_value->value, ops, user_ctx);
        *out_print_status = *out_ret == ESP_OK;
        return true;
    }
    if(dispatch_value->action == SLASHVIBE_DASHBOARD_DISPATCH_DETAIL) {
        *out_ret = slashvibe_dashboard_command_handle_detail(dispatch_value->value, ops, user_ctx);
        *out_print_status = *out_ret == ESP_OK;
        return true;
    }
    if(dispatch_value->action == SLASHVIBE_DASHBOARD_DISPATCH_TASK) {
        *out_ret = slashvibe_dashboard_command_handle_task(dispatch_value->value, io, ops, user_ctx);
        *out_print_status = *out_ret == ESP_OK;
        return true;
    }
    if(dispatch_value->action == SLASHVIBE_DASHBOARD_DISPATCH_DEBUG) {
        *out_ret = slashvibe_dashboard_command_handle_debug(dispatch_value->value, io, user_ctx);
        *out_print_status = false;
        return true;
    }

    return false;
}
