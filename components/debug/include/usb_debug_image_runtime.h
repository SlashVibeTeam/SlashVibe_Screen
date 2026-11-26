#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The receiving interface belongs to the same CDC owner. SHOW/CLEAR is handled by the LVGL worker;
 * Retain the pixels that are currently being executed after the timeout. Do not release them in advance, even for status queries or the next request. */
bool usb_debug_image_runtime_begin(size_t byte_count, uint32_t expected_crc);
bool usb_debug_image_runtime_write(size_t offset, const uint8_t *data, size_t length);
bool usb_debug_image_runtime_commit(void);
void usb_debug_image_runtime_abort(void);
bool usb_debug_image_runtime_clear(void);
bool usb_debug_image_runtime_release_for_ota(void);
bool usb_debug_image_runtime_is_visible(void);
void usb_debug_image_runtime_status(bool *receiving, bool *visible, size_t *written);
