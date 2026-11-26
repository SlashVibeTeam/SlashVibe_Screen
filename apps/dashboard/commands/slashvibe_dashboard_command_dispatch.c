#include "slashvibe_dashboard_command_dispatch.h"

#include <stddef.h>

#include "slashvibe_dashboard_command_dispatch_action.h"
#include "slashvibe_dashboard_command_dispatch_value.h"

bool slashvibe_dashboard_command_dispatch(const char *arg,
                                          const slashvibe_dashboard_command_io_t *io,
                                          const slashvibe_dashboard_command_ops_t *ops,
                                          void *user_ctx,
                                          esp_err_t *out_ret,
                                          bool *out_print_status)
{
    if(arg == NULL || out_ret == NULL || out_print_status == NULL) {
        return false;
    }

    slashvibe_dashboard_dispatch_value_t dispatch_value = {0};
    if(!slashvibe_dashboard_command_parse_dispatch_value(arg, &dispatch_value)) {
        return false;
    }

    return slashvibe_dashboard_command_dispatch_action(&dispatch_value,
                                                       io,
                                                       ops,
                                                       user_ctx,
                                                       out_ret,
                                                       out_print_status);
}
