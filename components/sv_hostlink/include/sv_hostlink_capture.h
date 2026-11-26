#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Only complete and read-only RGB565 snapshots are allowed for transmission, and LVGL types are not included.
 * After a successful take, the release must be called exactly once; an error return means no pixel delivery.
 * The memory of the provider remains valid until the release. Both entries must be bounded, and no sending interface calls must be made. */
typedef struct {
    uint32_t lease;
    const uint8_t *pixels;
    size_t size;
    uint16_t physical_width, physical_height, logical_width, logical_height, rotation;
    uint8_t bytes_per_pixel;
} sv_hostlink_capture_frame_t;
typedef struct {
    esp_err_t (*take)(sv_hostlink_capture_frame_t *frame);
    esp_err_t (*release)(const sv_hostlink_capture_frame_t *frame);
} sv_hostlink_capture_provider_t;
/* The startup layer's serial binding is enabled, and the interface remains alive until a restart. The command entry is called by a unique CDC reader. */
esp_err_t sv_hostlink_capture_configure(const sv_hostlink_capture_provider_t *provider);
void sv_hostlink_capture_request(uint8_t type, uint16_t seq, uint32_t generation);
#ifdef __cplusplus
}
#endif
