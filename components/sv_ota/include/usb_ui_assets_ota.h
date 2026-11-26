#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_partition.h"

#define USB_UI_ASSETS_BEGIN_SIZE 192U

/* USB maintenance interface for UI asset updates. */

/* After the session platform is successfully initialized, it uses the same serial maintenance worker as the App OTA.
 * The UI is updated only by the original OTA event owner. */
typedef struct {
    uint8_t state, running, configured, target;
    uint32_t accepted, durable, expected;
    bool has_bundle;
    uint8_t bundle[32];
} sv_ui_ota_progress_t;
void usb_ui_assets_ota_status(sv_ui_ota_progress_t *progress);
esp_err_t usb_ui_assets_ota_begin(size_t size, const uint8_t *payload, size_t length);
esp_err_t usb_ui_assets_ota_write(size_t offset, const uint8_t *data, size_t length);
esp_err_t usb_ui_assets_ota_finish(void);
esp_err_t usb_ui_assets_ota_abort(void);
bool usb_ui_assets_ota_has_bundle(void);
bool usb_ui_assets_ota_matches_app_begin(size_t size, const uint8_t *sha, size_t sha_length);
esp_err_t usb_ui_assets_ota_prepare_activation(const esp_partition_t *partition,
    size_t size, const uint8_t sha[32], const uint8_t elf_sha[32]);
void usb_ui_assets_ota_activation_committed(void);
