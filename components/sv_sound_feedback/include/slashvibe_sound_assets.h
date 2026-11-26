#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SV_SOUND_ASSET_STARTUP = 0,
    SV_SOUND_ASSET_ATTENTION,
    SV_SOUND_ASSET_READY,
    SV_SOUND_ASSET_ERROR,
    SV_SOUND_ASSET_SLOT_COUNT,
} sv_sound_asset_slot_t;

enum { SV_SOUND_ASSET_SAMPLE_RATE_HZ = 32000U };

esp_err_t sv_sound_assets_init(void);
/* Upload operations are serialized by the single maintenance transport owner.
 * Playback only uses the read-only metadata/data functions below. */
esp_err_t sv_sound_asset_upload_begin(sv_sound_asset_slot_t slot, uint32_t request_id,
                                      uint32_t length, const uint8_t sha256[32]);
esp_err_t sv_sound_asset_upload_write(sv_sound_asset_slot_t slot, uint32_t request_id,
                                      uint32_t offset, const void *chunk, size_t chunk_length);
esp_err_t sv_sound_asset_upload_end(sv_sound_asset_slot_t slot, uint32_t request_id);
esp_err_t sv_sound_asset_clear_slot(sv_sound_asset_slot_t slot);
void sv_sound_asset_abort(void);
bool sv_sound_asset_transfer_active(void);
bool sv_sound_asset_info(sv_sound_asset_slot_t slot, size_t *length);
esp_err_t sv_sound_asset_read(sv_sound_asset_slot_t slot,
                              size_t offset,
                              void *buffer,
                              size_t length);

#ifdef __cplusplus
}
#endif
