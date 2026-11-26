#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef void (*sv_recording_notify_t)(uint32_t session, uint32_t binding, uint32_t round, bool started);
esp_err_t sv_hostlink_set_recording_listener(sv_recording_notify_t listener);
bool sv_hostlink_recording_binding_current(uint32_t session, uint32_t binding);

typedef struct {
    uint32_t fps10, low10, avg_ms10, max_ms10;
} sv_hostlink_display_metrics_t;
/* The startup layer is serially bound before the communication task starts; the callback is bounded and read-only, and no operations are performed on LVGL.
 * The same entry can be re-bound without changing the binding during operation; report zero values when optional statistics are not accessed. */
esp_err_t sv_hostlink_set_display_metrics_reader(void (*reader)(sv_hostlink_display_metrics_t *));
#ifdef __cplusplus
}
#endif
