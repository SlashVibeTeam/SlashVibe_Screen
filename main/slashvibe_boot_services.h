#ifndef SLASHVIBE_BOOT_SERVICES_H
#define SLASHVIBE_BOOT_SERVICES_H

#include <stdbool.h>

#include "esp_err.h"

void sv_boot_services_prepare(void);
esp_err_t sv_boot_services_start_recovery(void);
esp_err_t sv_boot_services_wait_for_recovery(void);
/* Called before the application entry point; not used as a display or Dashboard readiness condition for startup.
 * Retain the services that have been initiated in case of failure. The caller must not continue to create applications. */
esp_err_t sv_boot_services_start(void);

#endif
