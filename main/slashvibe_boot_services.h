#ifndef SLASHVIBE_BOOT_SERVICES_H
#define SLASHVIBE_BOOT_SERVICES_H

#include <stdbool.h>

#include "esp_err.h"

esp_err_t sv_boot_services_prepare(void);
esp_err_t sv_boot_services_start_early_usb(void);
esp_err_t sv_boot_services_wait_for_early_usb(void);
/* Call before entering the application. Startup does not depend on display or Dashboard readiness.
 * On failure, started services stay active. The caller must stop application creation. */
esp_err_t sv_boot_services_start(void);

#endif
