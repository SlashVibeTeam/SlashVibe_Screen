#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The local validation boundary for the current resource package is specified, but the transmission protocol or activation behavior is not defined.
 * The read-only callback must fill the buffer completely; a false value will be returned in case of failure. Each request should not exceed READ_MAX.
 * image_size represents the actual length of the packet, not the partition capacity; padding outside the packet end is not allowed. */
enum {
    SV_UI_ASSET_PACK_READ_MAX = 256,
    SV_UI_ASSET_PACK_MAX_FILES = 16,
    SV_UI_ASSET_PACK_MAX_NAME = 64,
    SV_UI_ASSET_PACK_REQUIRED_COUNT = 5,
    SV_UI_ASSET_PACK_MAX_IMAGE_SIZE = 0x380000,
};

typedef bool (*sv_ui_asset_pack_read_cb_t)(void *context, size_t offset,
                                          void *buffer, size_t size);

typedef struct {
    sv_ui_asset_pack_read_cb_t read;
    void *context;
    size_t image_size;
} sv_ui_asset_pack_reader_t;

typedef enum {
    SV_UI_ASSET_PACK_OK = 0,
    SV_UI_ASSET_PACK_INVALID_ARGUMENT,
    SV_UI_ASSET_PACK_READ_FAILED,
    SV_UI_ASSET_PACK_INVALID_HEADER,
    SV_UI_ASSET_PACK_UNSUPPORTED_VERSION,
    SV_UI_ASSET_PACK_LIMIT_EXCEEDED,
    SV_UI_ASSET_PACK_OUT_OF_BOUNDS,
    SV_UI_ASSET_PACK_INVALID_NAME,
    SV_UI_ASSET_PACK_DUPLICATE_NAME,
    SV_UI_ASSET_PACK_OVERLAPPING_FILES,
    SV_UI_ASSET_PACK_INVALID_FILE_MARKER,
    SV_UI_ASSET_PACK_CHECKSUM_MISMATCH,
    SV_UI_ASSET_PACK_REQUIRED_FILE_MISSING,
    SV_UI_ASSET_PACK_INCOMPATIBLE_MANIFEST,
    SV_UI_ASSET_PACK_INVALID_FONT_CONTAINER,
} sv_ui_asset_pack_result_t;

typedef struct {
    size_t offset; /* Payload offset from the start of the pack, after the file marker. */
    size_t size;   /* The length of the original file, excluding the marker. */
} sv_ui_asset_pack_file_t;

typedef struct {
    size_t image_size;
    size_t payload_size;
    uint32_t file_count;
    uint16_t checksum;
    uint32_t schema;
    char pack_version[16]; /* "manifest" is left empty when not declared; "bundle binding" must match a non-empty version. */
    /* The order is fixed as cjk16, cjk24, cjk26, cjk32, manifest.txt. */
    sv_ui_asset_pack_file_t required[SV_UI_ASSET_PACK_REQUIRED_COUNT];
} sv_ui_asset_pack_info_t;

/* No memory allocation, no calls to LVGL, no writing to flash. Only verify the boundaries of MMAP and the font table container;
 * Rendering of glyphs is not guaranteed. The optional 16-bit summation is for format validation only and cannot replace everything.
 * Flash readback SHA-256; the successful loading of runtime fonts still requires confirmation by the UI owner.
 * The "info" field can be set to NULL. If it is set to non-NULL, the failure will result in a zero value, and the result will be published only upon successful execution. */
sv_ui_asset_pack_result_t sv_ui_asset_pack_validate(
    const sv_ui_asset_pack_reader_t *reader, bool verify_checksum,
    sv_ui_asset_pack_info_t *info);
const char *sv_ui_asset_pack_result_name(sv_ui_asset_pack_result_t result);
