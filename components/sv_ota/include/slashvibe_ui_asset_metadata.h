#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "slashvibe_ui_asset_pack.h"

/* Persistent metadata for UI asset update transactions. */

typedef enum {
    SV_UI_ASSET_METADATA_NONE = 0,
    SV_UI_ASSET_METADATA_VALID,
    SV_UI_ASSET_METADATA_CORRUPT,
} sv_ui_asset_metadata_state_t;

typedef enum {
    SV_UI_ASSET_PHASE_STAGING = 1,
    SV_UI_ASSET_PHASE_ASSETS_VERIFIED = 2,
    SV_UI_ASSET_PHASE_APP_PREPARED = 3,
    SV_UI_ASSET_PHASE_ABORTED = 4,
} sv_ui_asset_metadata_phase_t;

typedef struct {
    uint32_t generation;
    sv_ui_asset_metadata_phase_t phase;
    uint32_t slot;
    uint32_t asset_size;
    uint32_t app_size;
    uint32_t schema;
    uint8_t app_sha256[32];
    uint8_t app_elf_sha256[32];
    uint8_t asset_sha256[32];
    uint8_t bundle_id[32];
    char pack_version[16];
} sv_ui_asset_metadata_record_t;

/* For single maintenance workers, serial writing is used; load can be used for initiating read-only verification. If there is a failure, no record is published.
 * Only another slot of VALID running==configured is allowed; algebras are determined by persistent records.
 * Staging can reconstruct inactive bad records, while other phases must match the existing bundle and the stage. */
esp_err_t sv_ui_asset_metadata_load(unsigned slot,
    sv_ui_asset_metadata_record_t *record, sv_ui_asset_metadata_state_t *state);
esp_err_t sv_ui_asset_metadata_store(sv_ui_asset_metadata_record_t *record);
bool sv_ui_asset_metadata_layout_valid(void);
bool sv_ui_asset_metadata_matches_app(const sv_ui_asset_metadata_record_t *record,
    size_t size, const uint8_t sha256[32], const uint8_t elf_sha256[32]);
bool sv_ui_asset_metadata_matches_assets(const sv_ui_asset_metadata_record_t *record,
    size_t size, const uint8_t sha256[32], const sv_ui_asset_pack_info_t *pack);
const char *sv_ui_asset_metadata_phase_name(sv_ui_asset_metadata_state_t state,
    const sv_ui_asset_metadata_record_t *record);
