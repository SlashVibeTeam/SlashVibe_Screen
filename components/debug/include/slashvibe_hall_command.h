#pragma once
#include <stdbool.h>
#include "esp_err.h"
struct slashvibe_debug_command_io;
/* Called by the CDC owner. A remote command completes in poll(); callbacks
 * and context must remain valid until delivery or disconnect. */
esp_err_t slashvibe_hall_command_run(const char *arg,
    const struct slashvibe_debug_command_io *io, void *context);
void slashvibe_hall_command_poll(void);
/* CDC maintenance admission. Includes accepted work waiting for its worker. */
bool slashvibe_hall_command_active(void);
