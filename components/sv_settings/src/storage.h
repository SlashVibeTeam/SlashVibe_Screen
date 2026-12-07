#pragma once

#include "sv_settings.h"

/* Volume and its commit revision live in one blob, separate from the legacy
 * config record so an A/B rollback can still read the original settings. */
esp_err_t sv_settings_load_speaker_volume(uint16_t *bps, uint32_t *revision);
esp_err_t sv_settings_save_speaker_volume(uint16_t bps, uint32_t revision);
