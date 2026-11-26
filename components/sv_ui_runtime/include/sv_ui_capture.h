#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Independent RGB565 pixel copies; dimensions, rotation, and pixels are all derived from the same UI owner frame.
 * Only one snapshot should be delivered; after success, the caller must release the resource, not free it directly.
 * For the `take` function, it does not delay the delivery beyond the deadline. The UI that is still running will be reclaimed after the call is completed, and no information will be leaked to the caller.
 * It can be called from the background task; calls with display locks are prohibited. It only reads the existing screen content without triggering page updates. */
typedef struct {
    uint32_t lease;
    const uint8_t *pixels;
    size_t size;
    uint16_t physical_width, physical_height, logical_width, logical_height, rotation;
    uint8_t bytes_per_pixel;
} sv_ui_capture_frame_t;
esp_err_t sv_ui_capture_take(sv_ui_capture_frame_t *frame);
esp_err_t sv_ui_capture_release(const sv_ui_capture_frame_t *frame);
#ifdef __cplusplus
}
#endif
