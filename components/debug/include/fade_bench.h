#ifndef FADE_BENCH_H
#define FADE_BENCH_H

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The initiation, snapshot settings, and comprehensive statistics formatting are performed within the UI task.
 * running/snapshot_enabled only queries atomic flags and can be read by the backend; no LVGL objects are delivered to the backend. */
esp_err_t fade_bench_start(void);
esp_err_t fade_bench_start_fast(void);
esp_err_t fade_bench_start_fast_ppa(void);
bool fade_bench_running(void);
esp_err_t fade_bench_set_snapshot_enabled(bool enabled);
bool fade_bench_snapshot_enabled(void);
void fade_bench_format_status(char *buf, size_t buf_size);

#ifdef __cplusplus
}
#endif

#endif
