#pragma once

#include <stdbool.h>

/* Called by the settings owner with the service lock held. */
bool sv_settings_prepare_persistence(void);
void sv_settings_schedule_persistence(void);
