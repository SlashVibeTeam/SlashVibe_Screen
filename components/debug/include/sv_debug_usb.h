#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Dedicated application debug replies, one HDLC address-4 frame per result. */
void sv_debug_usb_printf(const char *format, ...);
bool sv_debug_usb_reply(const char *line);
esp_err_t sv_debug_usb_reply_bound(const char *line, uint32_t generation, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
