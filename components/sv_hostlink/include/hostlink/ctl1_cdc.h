#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

/* All calls belong to the existing CDC receive task. */
uint32_t usb_ctl1_now_ms(void);
uint32_t usb_ctl1_tx_failures(void); /* RX-owner diagnostic, cumulative across rebinds. */
void usb_ctl1_reset(void);
void usb_ctl1_receive(const uint8_t *data, size_t size);
bool usb_ctl1_poll(void); /* true while a reply has priority over periodic logs */

typedef struct {
    const char *board_name;
    const char *(*reset_name)(void);
    bool (*cdc_connected)(void);
    bool (*display_ready)(void);
    bool (*periodic_suppressed)(void);
    bool (*streaming_active)(void);
    esp_err_t (*set_streaming)(bool streaming);
    /* The CDC reader and worker can read the V7 display generation without
     * blocking. Zero means streaming is inactive. */
    uint32_t (*streaming_session)(void);
} usb_ctl1_platform_t;
/* During the startup phase, serial binding is performed. Strings and callbacks remain valid throughout the entire operation. */
esp_err_t usb_ctl1_configure_platform(const usb_ctl1_platform_t *platform);
const usb_ctl1_platform_t *usb_ctl1_platform(void);

bool usb_ctl1_platform_ready(void);
