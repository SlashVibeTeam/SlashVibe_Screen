#pragma once
#include "usb_ota_session_runtime.h"

/* Only used for resource transactions within the same component during sessions. The entry remains unchanged after initialization. */
const sv_ota_session_platform_t *sv_ota_session_platform(void);
bool sv_ota_session_platform_ready(void);
