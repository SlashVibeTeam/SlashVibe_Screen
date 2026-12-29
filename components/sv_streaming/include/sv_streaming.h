#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

esp_err_t sv_streaming_start(lv_display_t *display, void (*cancel_input)(void));
esp_err_t sv_streaming_set_mode(bool streaming);
bool sv_streaming_is_active(void);
/* Nonblocking. Advance the generation on display entry. Return 0 on exit or USB session loss. */
uint32_t sv_streaming_session(void);

/* Lifetime counters. Compare settled snapshots to account for in-flight frames. */
typedef struct {
    uint32_t received;
    uint32_t decoded;
    uint32_t submitted;
    uint32_t busy_drops;
    uint32_t decode_errors;
    const char *last_enter_step;
    esp_err_t last_enter_error;
} sv_streaming_stats_t;

sv_streaming_stats_t sv_streaming_get_stats(void);
void sv_streaming_usb_session_reset(void);
void sv_streaming_receive(const uint8_t *data, size_t size);
