#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_partition.h"
#include "slashvibe_ui_asset_pack.h"

#define SV_UI_ASSET_WRITER_CHUNK_MAX 512U
#define SV_UI_ASSET_WRITER_SECTOR_SIZE 4096U
#define SV_UI_ASSET_WRITER_CAPACITY 0x380000U
#define SV_UI_ASSET_WRITER_IDLE_TIMEOUT_MS 15000U
#define SV_UI_ASSET_WRITER_SHA256_SIZE 32U

typedef enum {
    SV_UI_ASSET_WRITER_IDLE = 0,
    SV_UI_ASSET_WRITER_RECEIVING,
    SV_UI_ASSET_WRITER_VERIFYING,
    SV_UI_ASSET_WRITER_VERIFIED,
    SV_UI_ASSET_WRITER_FAILED,
    SV_UI_ASSET_WRITER_ABORTED,
} sv_ui_asset_writer_state_t;

typedef struct {
    sv_ui_asset_writer_state_t state;
    esp_err_t error;
    size_t expected_size;
    /* The number of bytes of the chunk that were successfully accepted; cannot be used as a basis for further transmission after resetting. */
    size_t accepted_size;
    /* The continuous byte count of partition_write has been successfully completed; this does not indicate that the resource has passed the verification. */
    size_t durable_size;
    bool flash_touched;
    bool pack_checked;
    sv_ui_asset_pack_result_t pack_result;
    char source_app[17];
    char target_app[17];
    char target_ui[17];
    uint8_t verified_sha256[SV_UI_ASSET_WRITER_SHA256_SIZE];
} sv_ui_asset_writer_status_t;

/* For the local single owner component: All calls (including status) are executed serially by the same worker.
 * Without ownership of transport, LVGL, activated journal, or boot selection, resumption of the continuation is not supported.
 * Fixed RAM; begin does not erase, fills an entire sector before erasing each sector; finish reads and verifies the entire packet.
 * The context contains a 4 KiB buffer, which must be stored in static/heap persistent objects and cannot occupy USB.
 * The small stack of the worker; further integration also requires measuring the stack usage of the validator call chain on the target device.
 * The initialization is called only when the context is created for the first time. Subsequent lifecycle ends explicitly through abort/reset. */
typedef struct {
    sv_ui_asset_writer_status_t status;
    const esp_partition_t *source_app;
    const esp_partition_t *target_app;
    const esp_partition_t *target_ui;
    uint32_t last_activity_ms;
    size_t buffered_size;
    uint8_t expected_sha256[SV_UI_ASSET_WRITER_SHA256_SIZE];
    uint8_t buffer[SV_UI_ASSET_WRITER_SECTOR_SIZE];
} sv_ui_asset_writer_t;

void sv_ui_asset_writer_init(sv_ui_asset_writer_t *writer);
esp_err_t sv_ui_asset_writer_reset(sv_ui_asset_writer_t *writer);
esp_err_t sv_ui_asset_writer_begin(sv_ui_asset_writer_t *writer,
                                    size_t expected_size,
                                    const uint8_t *expected_sha256,
                                    size_t sha256_size,
                                    uint32_t now_ms);
esp_err_t sv_ui_asset_writer_write(sv_ui_asset_writer_t *writer,
                                    size_t offset, const void *data,
                                    size_t size, uint32_t now_ms);
esp_err_t sv_ui_asset_writer_finish(sv_ui_asset_writer_t *writer,
                                     uint32_t now_ms);
esp_err_t sv_ui_asset_writer_abort(sv_ui_asset_writer_t *writer);
/* now_ms must come from the same monotonic clock; 32-bit normal rewind is valid, while backward rewind results in a conservative timeout. */
bool sv_ui_asset_writer_poll_timeout(sv_ui_asset_writer_t *writer,
                                      uint32_t now_ms);
bool sv_ui_asset_writer_get_status(const sv_ui_asset_writer_t *writer,
                                    sv_ui_asset_writer_status_t *status);
