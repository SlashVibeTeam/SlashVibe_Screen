#pragma once

#include "esp_err.h"
#include "slashvibe_debug_command.h"

esp_err_t slashvibe_tx_usb_command_run(
    const char *arg,
    const slashvibe_debug_command_io_t *io,
    void *user_ctx);
