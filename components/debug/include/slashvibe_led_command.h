#pragma once

#include "slashvibe_debug_command.h"

/* Local LED diagnostic entry; if the request is omitted, it defaults to 0. A explicit request must be a non-zero uint32 value. */
esp_err_t slashvibe_led_command_run(const char *arg,
                                   const slashvibe_debug_command_io_t *io,
                                   void *user_ctx);
