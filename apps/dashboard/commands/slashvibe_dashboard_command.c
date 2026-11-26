#include "slashvibe_dashboard_command.h"

#include <stdbool.h>

#include "slashvibe_dashboard_command_dispatch.h"
#include "slashvibe_dashboard_command_help.h"
#include "slashvibe_dashboard_command_input.h"
#include "slashvibe_dashboard_command_ops.h"
#include "slashvibe_dashboard_command_request.h"
#include "slashvibe_dashboard_command_status.h"

esp_err_t slashvibe_dashboard_command_handle(const char *arg,
                                             const slashvibe_dashboard_command_io_t *io,
                                             const slashvibe_dashboard_command_ops_t *ops,
                                             void *user_ctx)
{
    arg = slashvibe_dashboard_command_input_normalize(arg);

    slashvibe_dashboard_command_request_t request = {0};
    if(!slashvibe_dashboard_command_parse_request(arg, &request)) {
        return ESP_ERR_INVALID_ARG;
    }

    if(request.action == SLASHVIBE_DASHBOARD_COMMAND_REQUEST_HELP) {
        slashvibe_dashboard_command_print_help(io, user_ctx);
        return ESP_OK;
    }

    if(!slashvibe_dashboard_command_has_ops(ops)) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = ESP_OK;
    bool print_status = true;
    if(!slashvibe_dashboard_command_dispatch(request.arg, io, ops, user_ctx, &ret, &print_status)) {
        ret = ESP_ERR_INVALID_ARG;
        print_status = false;
    }

    if(print_status && io != NULL && io->emit != NULL) {
        slashvibe_dashboard_command_print_status(io, ops, user_ctx);
    }

    return ret;
}
