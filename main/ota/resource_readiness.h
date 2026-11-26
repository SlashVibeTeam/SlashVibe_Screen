#pragma once
#include <stdbool.h>

/* Connect the system resource loading status to the OTA startup check, for registration during initialization. */
bool sv_ota_resources_ready(const char *partition, void *context);
