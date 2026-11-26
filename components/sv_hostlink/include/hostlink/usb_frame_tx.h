#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "sv_usb_hdlc.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A zero timeout tries to enqueue the entire frame without waiting. */
esp_err_t sv_usb_frame_write_bound(uint8_t address, const void *body, size_t size,
                                   uint32_t generation, uint32_t timeout_ms,
                                   uint32_t (*current_generation)(void));

#include "usb_cdc_runtime.h"
static inline esp_err_t sv_usb_frame_write(uint8_t address, const void *body, size_t size,
                                            uint32_t generation, uint32_t timeout_ms)
{
    return sv_usb_frame_write_bound(address, body, size, generation, timeout_ms,
                                    usb_cdc_runtime_connection_generation);
}

#ifdef __cplusplus
}
#endif
