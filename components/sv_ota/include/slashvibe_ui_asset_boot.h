#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/* UI asset startup and inspection. */

typedef struct {
    bool supported;
    char profile[32];
    uint8_t layout_sha256[32];
} sv_ui_asset_capability_t;

typedef struct {
    bool initialized;
    bool bundle_required;
    bool verified;
    bool ready;
    esp_err_t error;
    char partition[17];
    uint32_t size;
    uint32_t schema;
    char pack_version[16];
    uint8_t sha256[32];
    uint8_t bundle_id[32];
} sv_ui_asset_boot_status_t;

/* Check whether the resources for the target partition have been loaded. The callback must be concurrent-safe, bounded, and read-only for published resources.
 * The status indicates that flash is not used and the font is not loaded. When the callback is missing, the ready value is false. */
typedef bool (*sv_ui_asset_ready_cb_t)(const char *partition, void *context);

/* Call the function serially once before the startup layer and USB worker; the callback is copied, and the context remains valid during runtime.
 * Only initialization is repeated for the first binding and caching; the query does not re-calculate the entire package's SHA, nor does it rely on any UI implementation. */
void sv_ui_asset_boot_init(sv_ui_asset_ready_cb_t resources_ready, void *context);
void sv_ui_asset_boot_get_status(sv_ui_asset_boot_status_t *status);
void sv_ui_asset_boot_get_capability(sv_ui_asset_capability_t *capability);
bool sv_ui_asset_boot_confirmation_allowed(void);
void sv_ui_asset_hex_sha256(const uint8_t digest[32], char text[65]);
