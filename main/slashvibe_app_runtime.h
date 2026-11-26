#ifndef SLASHVIBE_APP_RUNTIME_H
#define SLASHVIBE_APP_RUNTIME_H

#include "esp_err.h"

/* Public displays and public services will be activated in sequence, and only after successful activation will the selected application be accessed. */
esp_err_t sv_app_runtime_start(void);

#endif
