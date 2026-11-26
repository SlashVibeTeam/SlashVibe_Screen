#include "slashvibe_ui_command_dashboard.h"

#include <stddef.h>

#include "slashvibe_dashboard_command.h"

esp_err_t slashvibe_ui_command_handle_dashboard(const char *arg,
                                                const slashvibe_ui_command_io_t *io,
                                                const slashvibe_ui_command_ops_t *ops,
                                                void *user_ctx)
{
    slashvibe_dashboard_command_io_t dashboard_io = {
        .emit = io != NULL ? io->emit : NULL,
    };
    return slashvibe_dashboard_command_handle(arg,
                                              &dashboard_io,
                                              ops != NULL ? ops->dashboard : NULL,
                                              user_ctx);
}
