#ifndef DISPLAY_BLEND_ACCEL_H
#define DISPLAY_BLEND_ACCEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Initialization, rendering switches, and full statistics are called in the UI task; frame mixing uses the caller's buffer.
 * For internal serial use, PPA is utilized. The processing will end before returning, and the shared display or PPA resources will not be closed. */
esp_err_t display_blend_accel_init(lv_display_t *display);
bool display_blend_accel_ready(void);
bool display_blend_accel_enabled(void);
void display_blend_accel_set_enabled(bool enabled);
esp_err_t display_blend_accel_blend_rgb565_to_white(const uint16_t *src,
                                                    uint16_t *dst,
                                                    size_t frame_bytes,
                                                    uint16_t width,
                                                    uint16_t height,
                                                    uint8_t opa);
void display_blend_accel_format_status(char *buf, size_t buf_size);

#ifdef __cplusplus
}
#endif

#endif
