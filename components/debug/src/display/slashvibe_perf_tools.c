#include "slashvibe_perf_tools.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "esp_heap_caps.h"
#include "esp_lv_adapter.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#include "bsp/display.h"
#include "motion_demo.h"
#include "slashvibe_ui_fonts.h"
#include "sv_screen_geometry.h"
#include "sv_ui_common_fonts.h"
#if CONFIG_SLASHVIBE_DRAW_PROBE_ENABLE
#include "slashvibe_parallel_draw.h"
#endif

#ifndef SLASHVIBE_AURORA_TEST
#define SLASHVIBE_AURORA_TEST 0
#endif

#define BENCH_ENABLE CONFIG_SLASHVIBE_BENCH_ENABLE
#define FPS_MONITOR_ENABLE CONFIG_SLASHVIBE_FPS_MONITOR_ENABLE

typedef struct {
    uintptr_t source;
    uint32_t total_us;
    uint32_t count;
} image_probe_t;

typedef struct {
    uint64_t id;
    uint32_t total_us;
    uint32_t pre_us;
    uint32_t render_us;
    uint32_t flush_us;
    uint32_t wait_us;
    uint32_t blocks;
    uint32_t pixels;
    uint32_t draw_us[12];
    uint32_t draw_max_us[12];
    uint32_t draw_count[12];
    image_probe_t images[16];
    uint32_t image_overflow;
    sv_perf_text_probe_t text;
} refresh_probe_t;

static refresh_probe_t s_refresh_probe;
static refresh_probe_t s_interval_probe;
static bool s_refresh_active;
static int64_t s_render_started_us;
static int64_t s_flush_started_us;
static int64_t s_wait_started_us;

typedef struct {
    lv_obj_t *box;
    lv_obj_t *label;
    lv_timer_t *timer;
    bool enabled;
    int64_t refr_start_us;
    int64_t window_start_us;
    uint32_t frames;
    uint64_t refr_sum_us;
    uint32_t refr_max_us;
    uint32_t fps10;
    uint32_t low10;
    uint32_t avg_ms10;
    uint32_t max_ms10;
    uint32_t dirty_areas;
    uint64_t dirty_pixels;
    uint32_t window_dirty_areas;
    uint64_t window_dirty_pixels;
    uint64_t total_refreshes;
    uint64_t total_invalidations;
    uint64_t completed_windows;
} perf_overlay_t;

static perf_overlay_t s_perf_overlay;
static portMUX_TYPE s_perf_overlay_mux = portMUX_INITIALIZER_UNLOCKED;

static uint32_t perf_buffer_height(void)
{
    return BSP_LCD_DRAW_BUFF_SIZE / BSP_LCD_H_RES;
}

static uint32_t perf_fixed_1dp(uint64_t numerator, uint64_t denominator)
{
    if(denominator == 0) return 0;
    return (uint32_t)((numerator * 10U + denominator / 2U) / denominator);
}

static uint32_t perf_fixed_ms_1dp(uint64_t us, uint32_t count)
{
    if(count == 0) return 0;
    return (uint32_t)((us + 50U * count) / (100U * count));
}

static void perf_overlay_reset_window(int64_t now_us)
{
    s_perf_overlay.window_start_us = now_us;
    s_perf_overlay.frames = 0;
    s_perf_overlay.refr_sum_us = 0;
    s_perf_overlay.refr_max_us = 0;
    s_perf_overlay.window_dirty_areas = 0;
    s_perf_overlay.window_dirty_pixels = 0;
}

static void perf_overlay_commit_window(int64_t now_us)
{
    int64_t elapsed_us = now_us - s_perf_overlay.window_start_us;
    if(elapsed_us < 1000000 || s_perf_overlay.frames == 0) return;

    s_perf_overlay.fps10 = perf_fixed_1dp((uint64_t)s_perf_overlay.frames * 1000000ULL,
                                          (uint64_t)elapsed_us);
    s_perf_overlay.low10 = s_perf_overlay.refr_max_us ?
                           perf_fixed_1dp(1000000ULL, s_perf_overlay.refr_max_us) :
                           0;
    s_perf_overlay.avg_ms10 = perf_fixed_ms_1dp(s_perf_overlay.refr_sum_us,
                                                s_perf_overlay.frames);
    s_perf_overlay.max_ms10 = s_perf_overlay.refr_max_us / 100U;
    s_perf_overlay.dirty_areas = s_perf_overlay.window_dirty_areas;
    s_perf_overlay.dirty_pixels = s_perf_overlay.window_dirty_pixels;
    s_perf_overlay.completed_windows++;
    perf_overlay_reset_window(now_us);
}

static void perf_overlay_display_event_cb(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    int64_t now_us = esp_timer_get_time();

    if(s_perf_overlay.window_start_us == 0) {
        portENTER_CRITICAL(&s_perf_overlay_mux);
        perf_overlay_reset_window(now_us);
        portEXIT_CRITICAL(&s_perf_overlay_mux);
    }

    portENTER_CRITICAL(&s_perf_overlay_mux);
    if(code == LV_EVENT_INVALIDATE_AREA) {
        s_perf_overlay.total_invalidations++;
        const lv_area_t *area = lv_event_get_param(event);
        if(area != NULL) {
            s_perf_overlay.window_dirty_areas++;
            s_perf_overlay.window_dirty_pixels += (uint64_t)lv_area_get_width(area) *
                                                  (uint64_t)lv_area_get_height(area);
        }
    } else if(code == LV_EVENT_REFR_START) {
        s_perf_overlay.refr_start_us = now_us;
        s_refresh_probe = (refresh_probe_t){.id = s_perf_overlay.total_refreshes + 1U};
        s_refresh_active = true;
        s_render_started_us = 0;
        s_flush_started_us = 0;
        s_wait_started_us = 0;
    } else if(code == LV_EVENT_RENDER_START) {
        s_render_started_us = now_us;
        s_refresh_probe.pre_us = (uint32_t)(now_us - s_perf_overlay.refr_start_us);
    } else if(code == LV_EVENT_RENDER_READY) {
        if(s_render_started_us > 0) {
            s_refresh_probe.render_us += (uint32_t)(now_us - s_render_started_us);
            s_render_started_us = 0;
        }
    } else if(code == LV_EVENT_FLUSH_START) {
        s_flush_started_us = now_us;
        const lv_area_t *area = lv_event_get_param(event);
        s_refresh_probe.blocks++;
        if(area != NULL) {
            s_refresh_probe.pixels += (uint32_t)lv_area_get_width(area) *
                                      (uint32_t)lv_area_get_height(area);
        }
    } else if(code == LV_EVENT_FLUSH_FINISH) {
        if(s_flush_started_us > 0) {
            s_refresh_probe.flush_us += (uint32_t)(now_us - s_flush_started_us);
            s_flush_started_us = 0;
        }
    } else if(code == LV_EVENT_FLUSH_WAIT_START) {
        s_wait_started_us = now_us;
    } else if(code == LV_EVENT_FLUSH_WAIT_FINISH) {
        if(s_wait_started_us > 0) {
            s_refresh_probe.wait_us += (uint32_t)(now_us - s_wait_started_us);
            s_wait_started_us = 0;
        }
    } else if(code == LV_EVENT_REFR_READY) {
        if(s_perf_overlay.refr_start_us > 0) {
            uint32_t elapsed = (uint32_t)(now_us - s_perf_overlay.refr_start_us);
            s_refresh_probe.total_us = elapsed;
            if(elapsed >= s_interval_probe.total_us) s_interval_probe = s_refresh_probe;
            s_refresh_active = false;
            s_perf_overlay.frames++;
            s_perf_overlay.total_refreshes++;
            s_perf_overlay.refr_sum_us += elapsed;
            if(elapsed > s_perf_overlay.refr_max_us) {
                s_perf_overlay.refr_max_us = elapsed;
            }
        }
        perf_overlay_commit_window(now_us);
    }
    portEXIT_CRITICAL(&s_perf_overlay_mux);
}

static void perf_overlay_update_label(void)
{
    if(s_perf_overlay.box == NULL || s_perf_overlay.label == NULL) return;

    sv_perf_overlay_status_t status;
    sv_perf_overlay_get_status(&status);
    if(!status.overlay_enabled) {
        lv_obj_add_flag(s_perf_overlay.box, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    char text[64];
    snprintf(text,
             sizeof(text),
             "FPS %lu.%lu  LOW %lu.%lu",
             (unsigned long)(status.fps10 / 10U),
             (unsigned long)(status.fps10 % 10U),
             (unsigned long)(status.low10 / 10U),
             (unsigned long)(status.low10 % 10U));
    lv_label_set_text(s_perf_overlay.label, text);
    lv_obj_clear_flag(s_perf_overlay.box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_perf_overlay.box);
}

static void perf_overlay_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    perf_overlay_update_label();
}

#if BENCH_ENABLE
static const char *BENCH_TAG = "FPSBENCH";

#define BENCH_STRESS_PERIOD_MS 80
#define BENCH_STATIC_PHASE_MS 5000
#define BENCH_STRESS_PHASE_MS 7000

typedef enum {
    BENCH_PHASE_STATIC = 0,
    BENCH_PHASE_STRESS,
    BENCH_PHASE_DONE,
} bench_phase_t;

typedef struct {
    int64_t refr_start_us;
    int64_t render_start_us;
    int64_t flush_start_us;
    int64_t window_start_us;
    uint32_t frames;
    uint32_t renders;
    uint32_t flushes;
    uint64_t refr_sum_us;
    uint64_t render_sum_us;
    uint64_t flush_sum_us;
    uint32_t refr_min_us;
    uint32_t refr_max_us;
} fps_bench_t;

static fps_bench_t s_fps_bench;
static bench_phase_t s_bench_phase = BENCH_PHASE_STATIC;
static uint32_t s_bench_phase_start_ms;
static size_t s_bench_strategy_index;
static bool s_bench_done;

static const MotionDemoBenchStrategy s_bench_strategies[] = {
    MOTION_DEMO_BENCH_INSTANT_SCROLL,
};

static MotionDemoBenchStrategy bench_current_strategy(void)
{
    return s_bench_strategies[s_bench_strategy_index];
}

static const char *bench_phase_name(void)
{
    switch(s_bench_phase) {
    case BENCH_PHASE_STATIC:
        return "static";
    case BENCH_PHASE_STRESS:
        return "stress";
    default:
        return "done";
    }
}

static void fps_bench_reset_window(int64_t now_us)
{
    s_fps_bench.window_start_us = now_us;
    s_fps_bench.frames = 0;
    s_fps_bench.renders = 0;
    s_fps_bench.flushes = 0;
    s_fps_bench.refr_sum_us = 0;
    s_fps_bench.render_sum_us = 0;
    s_fps_bench.flush_sum_us = 0;
    s_fps_bench.refr_min_us = UINT32_MAX;
    s_fps_bench.refr_max_us = 0;
}

static uint32_t fixed_1dp(uint64_t numerator, uint64_t denominator)
{
    if(denominator == 0) return 0;
    return (uint32_t)((numerator * 10U + denominator / 2U) / denominator);
}

static uint32_t fixed_ms_1dp(uint64_t us, uint32_t count)
{
    if(count == 0) return 0;
    return (uint32_t)((us + 50U * count) / (100U * count));
}

static void fps_bench_log_if_due(int64_t now_us)
{
    int64_t elapsed_us = now_us - s_fps_bench.window_start_us;
    if(elapsed_us < 1000000 || s_fps_bench.frames == 0) return;

    uint32_t fps10 = fixed_1dp((uint64_t)s_fps_bench.frames * 1000000ULL, (uint64_t)elapsed_us);
    uint32_t low10 = s_fps_bench.refr_max_us ? fixed_1dp(1000000ULL, s_fps_bench.refr_max_us) : 0;
    uint32_t avg_ms10 = fixed_ms_1dp(s_fps_bench.refr_sum_us, s_fps_bench.frames);
    uint32_t render_ms10 = fixed_ms_1dp(s_fps_bench.render_sum_us, s_fps_bench.renders);
    uint32_t flush_ms10 = fixed_ms_1dp(s_fps_bench.flush_sum_us, s_fps_bench.flushes);

    ESP_LOGI(BENCH_TAG,
             "bh=%lu phase=%s strategy=%s stress=%dms fps=%lu.%lu low=%lu.%lu avg_ms=%lu.%lu max_ms=%lu.%lu render_ms=%lu.%lu flush_ms=%lu.%lu frames=%lu flushes=%lu heap_int=%lu",
             (unsigned long)perf_buffer_height(),
             bench_phase_name(),
             motion_demo_bench_strategy_name(bench_current_strategy()),
             BENCH_STRESS_PERIOD_MS,
             (unsigned long)(fps10 / 10), (unsigned long)(fps10 % 10),
             (unsigned long)(low10 / 10), (unsigned long)(low10 % 10),
             (unsigned long)(avg_ms10 / 10), (unsigned long)(avg_ms10 % 10),
             (unsigned long)(s_fps_bench.refr_max_us / 1000), (unsigned long)((s_fps_bench.refr_max_us / 100) % 10),
             (unsigned long)(render_ms10 / 10), (unsigned long)(render_ms10 % 10),
             (unsigned long)(flush_ms10 / 10), (unsigned long)(flush_ms10 % 10),
             (unsigned long)s_fps_bench.frames,
             (unsigned long)s_fps_bench.flushes,
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

    fps_bench_reset_window(now_us);
}

static void fps_bench_display_event_cb(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    int64_t now_us = esp_timer_get_time();

    if(s_fps_bench.window_start_us == 0) {
        fps_bench_reset_window(now_us);
    }

    switch(code) {
    case LV_EVENT_REFR_START:
        s_fps_bench.refr_start_us = now_us;
        break;
    case LV_EVENT_REFR_READY:
        if(s_fps_bench.refr_start_us > 0) {
            uint32_t elapsed = (uint32_t)(now_us - s_fps_bench.refr_start_us);
            s_fps_bench.frames++;
            s_fps_bench.refr_sum_us += elapsed;
            if(elapsed < s_fps_bench.refr_min_us) s_fps_bench.refr_min_us = elapsed;
            if(elapsed > s_fps_bench.refr_max_us) s_fps_bench.refr_max_us = elapsed;
        }
        fps_bench_log_if_due(now_us);
        break;
    case LV_EVENT_RENDER_START:
        s_fps_bench.render_start_us = now_us;
        break;
    case LV_EVENT_RENDER_READY:
        if(s_fps_bench.render_start_us > 0) {
            s_fps_bench.renders++;
            s_fps_bench.render_sum_us += (uint32_t)(now_us - s_fps_bench.render_start_us);
        }
        break;
    case LV_EVENT_FLUSH_START:
    case LV_EVENT_FLUSH_WAIT_START:
        s_fps_bench.flush_start_us = now_us;
        break;
    case LV_EVENT_FLUSH_FINISH:
    case LV_EVENT_FLUSH_WAIT_FINISH:
        if(s_fps_bench.flush_start_us > 0) {
            s_fps_bench.flushes++;
            s_fps_bench.flush_sum_us += (uint32_t)(now_us - s_fps_bench.flush_start_us);
        }
        break;
    default:
        break;
    }
}

static void stress_scroll_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if(s_bench_phase != BENCH_PHASE_STRESS || s_bench_done) return;
    motion_demo_handle_key(LV_KEY_DOWN);
}

static void bench_begin_phase(bench_phase_t phase, uint32_t now_ms)
{
    s_bench_phase = phase;
    s_bench_phase_start_ms = now_ms;
    fps_bench_reset_window(esp_timer_get_time());
    ESP_LOGI(BENCH_TAG,
             "BEGIN bh=%lu phase=%s strategy=%s duration_ms=%lu",
             (unsigned long)perf_buffer_height(),
             bench_phase_name(),
             motion_demo_bench_strategy_name(bench_current_strategy()),
             (unsigned long)(phase == BENCH_PHASE_STATIC ? BENCH_STATIC_PHASE_MS : BENCH_STRESS_PHASE_MS));
}

static void bench_control_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if(s_bench_done) return;

    uint32_t now_ms = lv_tick_get();
    uint32_t phase_ms = now_ms - s_bench_phase_start_ms;

    if(s_bench_phase == BENCH_PHASE_STATIC && phase_ms >= BENCH_STATIC_PHASE_MS) {
        bench_begin_phase(BENCH_PHASE_STRESS, now_ms);
    }
    else if(s_bench_phase == BENCH_PHASE_STRESS && phase_ms >= BENCH_STRESS_PHASE_MS) {
        s_bench_strategy_index++;
        if(s_bench_strategy_index >= sizeof(s_bench_strategies) / sizeof(s_bench_strategies[0])) {
            s_bench_done = true;
            s_bench_phase = BENCH_PHASE_DONE;
            ESP_LOGI(BENCH_TAG, "DONE bh=%lu", (unsigned long)perf_buffer_height());
            return;
        }

        motion_demo_set_bench_strategy(bench_current_strategy());
        bench_begin_phase(BENCH_PHASE_STATIC, now_ms);
    }
}
#endif

#if FPS_MONITOR_ENABLE
static const char *FPS_TAG = "FPSMON";

typedef struct {
    int64_t refr_start_us;
    int64_t window_start_us;
    uint32_t frames;
    uint64_t refr_sum_us;
    uint32_t refr_max_us;
} fps_monitor_t;

static fps_monitor_t s_fps_monitor;

static void fps_monitor_reset_window(int64_t now_us)
{
    s_fps_monitor.window_start_us = now_us;
    s_fps_monitor.frames = 0;
    s_fps_monitor.refr_sum_us = 0;
    s_fps_monitor.refr_max_us = 0;
}

static uint32_t fps_monitor_fixed_1dp(uint64_t numerator, uint64_t denominator)
{
    if(denominator == 0) return 0;
    return (uint32_t)((numerator * 10U + denominator / 2U) / denominator);
}

static uint32_t fps_monitor_fixed_ms_1dp(uint64_t us, uint32_t count)
{
    if(count == 0) return 0;
    return (uint32_t)((us + 50U * count) / (100U * count));
}

static void fps_monitor_log_if_due(int64_t now_us)
{
    int64_t elapsed_us = now_us - s_fps_monitor.window_start_us;
    if(elapsed_us < 1000000 || s_fps_monitor.frames == 0) return;

    uint32_t fps10 = fps_monitor_fixed_1dp((uint64_t)s_fps_monitor.frames * 1000000ULL,
                                           (uint64_t)elapsed_us);
    uint32_t low10 = s_fps_monitor.refr_max_us ?
        fps_monitor_fixed_1dp(1000000ULL, s_fps_monitor.refr_max_us) : 0;
    uint32_t avg_ms10 = fps_monitor_fixed_ms_1dp(s_fps_monitor.refr_sum_us,
                                                 s_fps_monitor.frames);

    ESP_LOGI(FPS_TAG,
             "fps=%lu.%lu low=%lu.%lu avg_ms=%lu.%lu max_ms=%lu.%lu frames=%lu heap_int=%lu",
             (unsigned long)(fps10 / 10), (unsigned long)(fps10 % 10),
             (unsigned long)(low10 / 10), (unsigned long)(low10 % 10),
             (unsigned long)(avg_ms10 / 10), (unsigned long)(avg_ms10 % 10),
             (unsigned long)(s_fps_monitor.refr_max_us / 1000),
             (unsigned long)((s_fps_monitor.refr_max_us / 100) % 10),
             (unsigned long)s_fps_monitor.frames,
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

    fps_monitor_reset_window(now_us);
}

static void fps_monitor_display_event_cb(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    int64_t now_us = esp_timer_get_time();

    if(s_fps_monitor.window_start_us == 0) {
        fps_monitor_reset_window(now_us);
    }

    if(code == LV_EVENT_REFR_START) {
        s_fps_monitor.refr_start_us = now_us;
    }
    else if(code == LV_EVENT_REFR_READY) {
        if(s_fps_monitor.refr_start_us > 0) {
            uint32_t elapsed = (uint32_t)(now_us - s_fps_monitor.refr_start_us);
            s_fps_monitor.frames++;
            s_fps_monitor.refr_sum_us += elapsed;
            if(elapsed > s_fps_monitor.refr_max_us) {
                s_fps_monitor.refr_max_us = elapsed;
            }
        }
        fps_monitor_log_if_due(now_us);
    }
}
#endif

void sv_perf_overlay_create(lv_obj_t *parent)
{
    if(parent == NULL || s_perf_overlay.box != NULL) {
        return;
    }

    s_perf_overlay.box = lv_obj_create(parent);
    lv_obj_remove_style_all(s_perf_overlay.box);
    lv_obj_set_size(s_perf_overlay.box, 206, 36);
    lv_obj_align(s_perf_overlay.box, LV_ALIGN_TOP_RIGHT,
                 SV_SCREEN_VISIBLE_W - SV_SCREEN_PANEL_W - 12, 12);
    lv_obj_set_style_bg_color(s_perf_overlay.box, lv_color_hex(0x081220), 0);
    lv_obj_set_style_bg_opa(s_perf_overlay.box, 216, 0);
    lv_obj_set_style_border_color(s_perf_overlay.box, lv_color_hex(0x3DC9FF), 0);
    lv_obj_set_style_border_opa(s_perf_overlay.box, 160, 0);
    lv_obj_set_style_border_width(s_perf_overlay.box, 1, 0);
    lv_obj_set_style_radius(s_perf_overlay.box, 8, 0);
    lv_obj_set_style_pad_all(s_perf_overlay.box, 0, 0);
    lv_obj_clear_flag(s_perf_overlay.box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_perf_overlay.box, LV_OBJ_FLAG_HIDDEN);

    s_perf_overlay.label = lv_label_create(s_perf_overlay.box);
    lv_obj_remove_style_all(s_perf_overlay.label);
    lv_obj_set_size(s_perf_overlay.label, 206, 36);
    lv_obj_set_pos(s_perf_overlay.label, 0, 0);
    lv_obj_set_style_text_font(s_perf_overlay.label, SV_UI_FONT_GEIST_MEDIUM_14, 0);
    lv_obj_set_style_text_color(s_perf_overlay.label, lv_color_hex(0xE8EEF1), 0);
    lv_obj_set_style_text_align(s_perf_overlay.label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_perf_overlay.label, LV_LABEL_LONG_CLIP);
    lv_label_set_text(s_perf_overlay.label, "FPS 0.0  LOW 0.0");

    s_perf_overlay.timer = lv_timer_create(perf_overlay_timer_cb, 250, NULL);
    perf_overlay_update_label();
}

void sv_perf_overlay_set_enabled(bool enabled)
{
    portENTER_CRITICAL(&s_perf_overlay_mux);
    s_perf_overlay.enabled = enabled;
    portEXIT_CRITICAL(&s_perf_overlay_mux);
}

bool sv_perf_overlay_enabled(void)
{
    portENTER_CRITICAL(&s_perf_overlay_mux);
    const bool enabled = s_perf_overlay.enabled;
    portEXIT_CRITICAL(&s_perf_overlay_mux);
    return enabled;
}

void sv_perf_overlay_toggle(void)
{
    sv_perf_overlay_set_enabled(!sv_perf_overlay_enabled());
}

void sv_perf_format_refresh_probe(char *buf, size_t size)
{
    if(buf == NULL || size == 0) return;
    refresh_probe_t probe;
    portENTER_CRITICAL(&s_perf_overlay_mux);
    probe = s_interval_probe;
    s_interval_probe = (refresh_probe_t){0};
    portEXIT_CRITICAL(&s_perf_overlay_mux);
    int used = snprintf(buf, size,
             " rf=%llu rt=%lu pre=%lu ren=%lu fl=%lu fw=%lu nb=%lu px=%lu",
             (unsigned long long)probe.id,
             (unsigned long)probe.total_us,
             (unsigned long)probe.pre_us,
             (unsigned long)probe.render_us,
             (unsigned long)probe.flush_us,
             (unsigned long)probe.wait_us,
             (unsigned long)probe.blocks,
             (unsigned long)probe.pixels);
    if(used < 0 || (size_t)used >= size) return;
#if CONFIG_SLASHVIBE_DRAW_PROBE_ENABLE
    unsigned dominant = 1;
    for(unsigned category = 2; category < 12; category++) {
        if(probe.draw_us[category] > probe.draw_us[dominant]) dominant = category;
    }
    unsigned image_index = 0;
    for(unsigned index = 1; index < 16; index++) {
        if(probe.images[index].total_us > probe.images[image_index].total_us) image_index = index;
    }
    int extra = snprintf(buf + used, size - (size_t)used,
             " dt=%u du=%lu dm=%lu dn=%lu dw=%lu",
             dominant, (unsigned long)probe.draw_us[dominant],
             (unsigned long)probe.draw_max_us[dominant],
             (unsigned long)probe.draw_count[dominant],
             (unsigned long)probe.draw_us[0]);
    if(extra < 0 || (size_t)extra >= size - (size_t)used) return;
    used += extra;
    if(dominant == LV_DRAW_TASK_TYPE_LABEL || dominant == LV_DRAW_TASK_TYPE_FILL) {
        unsigned font_index = 0;
        for(unsigned index = 1; index < 8; index++) {
            if(probe.text.sources[index].max_us > probe.text.sources[font_index].max_us) font_index = index;
        }
        const sv_perf_bitmap_source_t *font = &probe.text.sources[font_index];
        snprintf(buf + used, size - (size_t)used,
                 " gd=%lu/%lu gb=%lu/%lu gm=%lu/%lu gx=%u/%u/%lu/%u/%u/%lx/%lx go=%lu",
                 (unsigned long)probe.text.descriptor_us, (unsigned long)probe.text.descriptor_count,
                 (unsigned long)probe.text.bitmap_us, (unsigned long)probe.text.bitmap_count,
                 (unsigned long)probe.text.blend_us, (unsigned long)probe.text.blend_count,
                 font->bpp, font->format, (unsigned long)font->max_us,
                 font->glyph_width, font->glyph_height,
                 (unsigned long)font->bitmap_address, (unsigned long)font->buffer_address,
                 (unsigned long)probe.text.source_overflow);
        return;
    }
    snprintf(buf + used, size - (size_t)used,
             " ip=%lx it=%lu ic=%lu io=%lu",
             (unsigned long)probe.images[image_index].source,
             (unsigned long)probe.images[image_index].total_us,
             (unsigned long)probe.images[image_index].count,
             (unsigned long)probe.image_overflow);
#endif
}

void sv_perf_record_draw_duration(unsigned category, uint32_t elapsed_us)
{
    if(category >= 12) return;
    portENTER_CRITICAL(&s_perf_overlay_mux);
    if(s_refresh_active) {
        s_refresh_probe.draw_us[category] += elapsed_us;
        s_refresh_probe.draw_count[category]++;
        if(elapsed_us > s_refresh_probe.draw_max_us[category]) {
            s_refresh_probe.draw_max_us[category] = elapsed_us;
        }
    }
    portEXIT_CRITICAL(&s_perf_overlay_mux);
}

void sv_perf_record_image_duration(const void *source, uint32_t elapsed_us)
{
    if(source == NULL) return;
    portENTER_CRITICAL(&s_perf_overlay_mux);
    if(s_refresh_active) {
        unsigned index;
        for(index = 0; index < 16; index++) {
            image_probe_t *entry = &s_refresh_probe.images[index];
            if(entry->source == 0 || entry->source == (uintptr_t)source) {
                entry->source = (uintptr_t)source;
                entry->total_us += elapsed_us;
                entry->count++;
                break;
            }
        }
        if(index == 16) s_refresh_probe.image_overflow++;
    }
    portEXIT_CRITICAL(&s_perf_overlay_mux);
}

void sv_perf_record_text_duration(const sv_perf_text_probe_t *probe)
{
    if(probe == NULL) return;
    portENTER_CRITICAL(&s_perf_overlay_mux);
    if(s_refresh_active) {
        s_refresh_probe.text.descriptor_us += probe->descriptor_us;
        s_refresh_probe.text.descriptor_count += probe->descriptor_count;
        s_refresh_probe.text.bitmap_us += probe->bitmap_us;
        s_refresh_probe.text.bitmap_count += probe->bitmap_count;
        s_refresh_probe.text.blend_us += probe->blend_us;
        s_refresh_probe.text.blend_count += probe->blend_count;
        s_refresh_probe.text.source_overflow += probe->source_overflow;
        for(unsigned source_index = 0; source_index < 8; source_index++) {
            const sv_perf_bitmap_source_t *source = &probe->sources[source_index];
            if(source->font == NULL) continue;
            unsigned index;
            for(index = 0; index < 8; index++) {
                sv_perf_bitmap_source_t *target = &s_refresh_probe.text.sources[index];
                if(target->font == NULL || target->font == source->font) {
                    target->font = source->font;
                    target->bpp = source->bpp;
                    target->format = source->format;
                    target->total_us += source->total_us;
                    target->count += source->count;
                    if(source->max_us >= target->max_us) {
                        target->max_us = source->max_us;
                        target->bitmap_address = source->bitmap_address;
                        target->buffer_address = source->buffer_address;
                        target->glyph_width = source->glyph_width;
                        target->glyph_height = source->glyph_height;
                    }
                    break;
                }
            }
            if(index == 8) s_refresh_probe.text.source_overflow += source->count;
        }
    }
    portEXIT_CRITICAL(&s_perf_overlay_mux);
}

void sv_perf_overlay_format_status(char *buf, size_t size)
{
    if(buf == NULL || size == 0) return;

    sv_perf_overlay_status_t status;
    sv_perf_overlay_get_status(&status);
    snprintf(buf,
             size,
             "SVDBG:UI DEBUG bh=%lu fps_overlay=%s fps=%lu.%lu low=%lu.%lu avg_ms=%lu.%lu max_ms=%lu.%lu dirty_areas=%lu dirty_px=%llu refresh_total=%llu invalidation_total=%llu windows_completed=%llu psram_free=%lu lvgl_running=%s lvgl_runtime_us32=%lu lvgl_core=%d sample_us=%llu ui_assets=%s ui_fonts=%s",
             (unsigned long)perf_buffer_height(),
             status.overlay_enabled ? "on" : "off",
             (unsigned long)(status.fps10 / 10U),
             (unsigned long)(status.fps10 % 10U),
             (unsigned long)(status.low10 / 10U),
             (unsigned long)(status.low10 % 10U),
             (unsigned long)(status.avg_ms10 / 10U),
             (unsigned long)(status.avg_ms10 % 10U),
             (unsigned long)(status.max_ms10 / 10U),
             (unsigned long)(status.max_ms10 % 10U),
             (unsigned long)status.dirty_areas,
             (unsigned long long)status.dirty_pixels,
             (unsigned long long)status.total_refreshes,
             (unsigned long long)status.total_invalidations,
             (unsigned long long)status.completed_windows,
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             status.lvgl_worker_running ? "yes" : "no",
             (unsigned long)status.lvgl_worker_runtime_us32,
             (int)status.lvgl_worker_core,
             (unsigned long long)status.sample_time_us,
             sv_ui_font_assets_partition(),
             sv_ui_font_assets_ready() ? "ready" : "fallback");
}

void sv_perf_overlay_get_status(sv_perf_overlay_status_t *status)
{
    if(status == NULL) {
        return;
    }

    esp_lv_adapter_runtime_snapshot_t worker = {.core_id = -1};
    const esp_err_t worker_result = esp_lv_adapter_get_runtime_snapshot(&worker);

    portENTER_CRITICAL(&s_perf_overlay_mux);
    *status = (sv_perf_overlay_status_t) {
        .overlay_enabled = s_perf_overlay.enabled,
        .fps10 = s_perf_overlay.fps10,
        .low10 = s_perf_overlay.low10,
        .avg_ms10 = s_perf_overlay.avg_ms10,
        .max_ms10 = s_perf_overlay.max_ms10,
        .dirty_areas = s_perf_overlay.dirty_areas,
        .dirty_pixels = s_perf_overlay.dirty_pixels,
        .total_refreshes = s_perf_overlay.total_refreshes,
        .total_invalidations = s_perf_overlay.total_invalidations,
        .completed_windows = s_perf_overlay.completed_windows,
        .lvgl_worker_running = worker_result == ESP_OK && worker.running,
        .lvgl_worker_core = worker.core_id,
        .lvgl_worker_runtime_us32 = worker.runtime_us32,
        .sample_time_us = worker.sample_time_us,
    };
    portEXIT_CRITICAL(&s_perf_overlay_mux);
}

void sv_perf_tools_attach_display(lv_display_t *display)
{
    if(display == NULL) {
        return;
    }
#if CONFIG_SLASHVIBE_DRAW_PROBE_ENABLE
    sv_parallel_draw_attach(display);
#endif

    lv_display_add_event_cb(display, perf_overlay_display_event_cb, LV_EVENT_ALL, NULL);
#if BENCH_ENABLE
    lv_display_add_event_cb(display, fps_bench_display_event_cb, LV_EVENT_ALL, NULL);
#endif
#if FPS_MONITOR_ENABLE
    lv_display_add_event_cb(display, fps_monitor_display_event_cb, LV_EVENT_ALL, NULL);
#endif
}

void sv_perf_bench_start(void)
{
#if BENCH_ENABLE && !SLASHVIBE_AURORA_TEST
    motion_demo_set_bench_strategy(bench_current_strategy());
    bench_begin_phase(BENCH_PHASE_STATIC, lv_tick_get());
#endif
}

void sv_perf_bench_create_timers(void)
{
#if BENCH_ENABLE && !SLASHVIBE_AURORA_TEST
    lv_timer_create(stress_scroll_timer_cb, BENCH_STRESS_PERIOD_MS, NULL);
    lv_timer_create(bench_control_timer_cb, 100, NULL);
#endif
}
