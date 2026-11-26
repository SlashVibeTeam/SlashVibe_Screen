#ifndef SLASHVIBE_PERF_TOOLS_H
#define SLASHVIBE_PERF_TOOLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"

typedef struct {
    bool overlay_enabled;
    uint32_t fps10;
    uint32_t low10;
    uint32_t avg_ms10;
    uint32_t max_ms10;
    uint32_t dirty_areas;
    uint64_t dirty_pixels;
    uint64_t total_refreshes;
    uint64_t total_invalidations;
    uint64_t completed_windows;
    bool lvgl_worker_running;
    int32_t lvgl_worker_core;
    uint32_t lvgl_worker_runtime_us32;
    uint64_t sample_time_us;
} sv_perf_overlay_status_t;

/* The entry for the create/attach/bench timer is called by the UI task; the drawing timing is reported by the original rendering worker.
 * The status reading and enabled flag are used within the critical section of the component; the overlay object is only updated by the UI timer. */
void sv_perf_tools_attach_display(lv_display_t *display);
void sv_perf_overlay_create(lv_obj_t *parent);
void sv_perf_overlay_set_enabled(bool enabled);
bool sv_perf_overlay_enabled(void);
void sv_perf_overlay_toggle(void);
void sv_perf_overlay_format_status(char *buf, size_t size);
void sv_perf_format_refresh_probe(char *buf, size_t size);
void sv_perf_record_draw_duration(unsigned category, uint32_t elapsed_us);
void sv_perf_record_image_duration(const void *source, uint32_t elapsed_us);
typedef struct {
    const lv_font_t *font;
    uint32_t total_us;
    uint32_t count;
    uint32_t max_us;
    uintptr_t bitmap_address;
    uintptr_t buffer_address;
    uint16_t glyph_width;
    uint16_t glyph_height;
    uint8_t bpp;
    uint8_t format;
} sv_perf_bitmap_source_t;

typedef struct {
    uint32_t descriptor_us;
    uint32_t descriptor_count;
    uint32_t bitmap_us;
    uint32_t bitmap_count;
    uint32_t blend_us;
    uint32_t blend_count;
    sv_perf_bitmap_source_t sources[8];
    uint32_t source_overflow;
} sv_perf_text_probe_t;
void sv_perf_record_text_duration(const sv_perf_text_probe_t *probe);
void sv_perf_overlay_get_status(sv_perf_overlay_status_t *status);
void sv_perf_bench_start(void);
void sv_perf_bench_create_timers(void);

#endif
