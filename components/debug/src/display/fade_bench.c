#include <stdatomic.h>
#include "fade_bench.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "bsp/display.h"
#include "display_blend_accel.h"
#include "esp_cache.h"
#include "esp_lv_adapter.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "sdkconfig.h"
#include "src/others/snapshot/lv_snapshot.h"

#define FADE_BENCH_PERIOD_MS 16U
#define FADE_BENCH_DURATION_MS 3200U
#define FADE_BENCH_MAX_OPA LV_OPA_60
#define FADE_BENCH_SNAPSHOT_RUNTIME_SUPPORTED 0
#define FADE_BENCH_FAST_DUMMY_DRAW_SUPPORTED 0
#define FADE_BENCH_FAST_WORKER_TIMEOUT_MS 200U

#if CONFIG_FREERTOS_NUMBER_OF_CORES > 1
#define FADE_BENCH_FAST_PARALLEL 1
#define FADE_BENCH_FAST_TASK_CORE 1
#define FADE_BENCH_FAST_WORKER_CORE 0
#else
#define FADE_BENCH_FAST_PARALLEL 0
#endif

#if FADE_BENCH_FAST_DUMMY_DRAW_SUPPORTED
typedef struct {
    const uint16_t *src;
    uint16_t *dst;
    size_t offset;
    size_t pixels;
    uint8_t opa;
} fade_bench_fast_job_t;
#endif

static lv_obj_t *s_overlay;
static lv_obj_t *s_snapshot_img;
#if LV_USE_SNAPSHOT
static lv_draw_buf_t *s_snapshot_buf;
#endif
static lv_timer_t *s_timer;
static uint32_t s_started_ms;
static uint32_t s_frames;
static atomic_bool s_running;
static bool s_event_cb_registered;
static bool s_collecting;
static atomic_bool s_snapshot_enabled;
static bool s_snapshot_active;
static bool s_snapshot_last_ok;
static esp_err_t s_snapshot_last_ret = ESP_ERR_INVALID_STATE;
static uint32_t s_snapshot_capture_ms10;
static uint32_t s_snapshot_w;
static uint32_t s_snapshot_h;
static uint32_t s_snapshot_bytes;
static bool s_fast_mode;
static bool s_fast_dummy_active;
static void *s_fast_base_fb;
static void *s_fast_out_fb[2];
static size_t s_fast_fb_size;
static uint16_t s_fast_hor_res;
static uint16_t s_fast_ver_res;
static uint8_t s_fast_color_bytes;
static uint8_t s_fast_out_idx;
static esp_err_t s_fast_last_ret = ESP_ERR_INVALID_STATE;
static bool s_last_run_fast;
static lv_display_t *s_fast_display;
#if FADE_BENCH_FAST_DUMMY_DRAW_SUPPORTED
static TaskHandle_t s_fast_task;
static TaskHandle_t s_fast_worker_task;
static fade_bench_fast_job_t s_fast_worker_job;
static volatile bool s_fast_worker_stop;
#endif
static bool s_fast_parallel_ready;
static uint32_t s_fast_parallel_frames;
static uint32_t s_fast_parallel_timeouts;
static bool s_fast_try_ppa;
static bool s_last_run_ppa;
static uint32_t s_fast_ppa_frames;
static uint32_t s_fast_ppa_fallbacks;
static esp_err_t s_fast_ppa_last_ret = ESP_ERR_INVALID_STATE;

typedef struct {
    int64_t start_us;
    int64_t end_us;
    int64_t refr_start_us;
    int64_t render_start_us;
    int64_t flush_start_us;
    int64_t last_refr_ready_us;
    uint32_t refr_frames;
    uint32_t interval_count;
    uint32_t renders;
    uint32_t flushes;
    uint64_t refr_sum_us;
    uint64_t render_sum_us;
    uint64_t flush_sum_us;
    uint64_t interval_sum_us;
    uint32_t refr_max_us;
    uint32_t render_max_us;
    uint32_t flush_max_us;
    uint32_t interval_max_us;
} fade_bench_stats_t;

static fade_bench_stats_t s_stats;

static uint32_t fixed_1dp(uint64_t numerator, uint64_t denominator)
{
    if(denominator == 0) {
        return 0;
    }
    return (uint32_t)((numerator * 10U + denominator / 2U) / denominator);
}

static uint32_t avg_ms_1dp(uint64_t us, uint32_t count)
{
    if(count == 0) {
        return 0;
    }
    return (uint32_t)((us + 50ULL * count) / (100ULL * count));
}

static void fade_bench_stats_reset(void)
{
    s_stats = (fade_bench_stats_t) {
        .start_us = esp_timer_get_time(),
    };
    s_collecting = true;
}

static void fade_bench_hide_snapshot(void)
{
    if(s_snapshot_img) {
        lv_obj_add_flag(s_snapshot_img, LV_OBJ_FLAG_HIDDEN);
        lv_obj_invalidate(s_snapshot_img);
    }
    s_snapshot_active = false;
}

static void fade_bench_hide_overlay(void)
{
    if(s_overlay) {
        lv_obj_set_style_bg_opa(s_overlay, LV_OPA_TRANSP, 0);
        lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
    }
}

static void fade_bench_disable_fast_mode(void)
{
    if(s_fast_dummy_active) {
        (void)esp_lv_adapter_set_dummy_draw(s_fast_display, false);
        s_fast_dummy_active = false;
    }

    s_fast_mode = false;
    s_fast_display = NULL;
    s_fast_base_fb = NULL;
    s_fast_out_fb[0] = NULL;
    s_fast_out_fb[1] = NULL;
    s_fast_out_idx = 0;
    s_fast_parallel_ready = false;
    s_fast_try_ppa = false;
}

static void fade_bench_end_animation(void)
{
    bool lock_taken = (bsp_display_lock(2000) == ESP_OK);
    if(lock_taken) {
        fade_bench_disable_fast_mode();
        fade_bench_hide_overlay();
        fade_bench_hide_snapshot();
    } else {
        s_fast_mode = false;
        s_fast_display = NULL;
        s_fast_base_fb = NULL;
        s_fast_out_fb[0] = NULL;
        s_fast_out_fb[1] = NULL;
        s_fast_out_idx = 0;
        s_fast_parallel_ready = false;
        s_fast_try_ppa = false;
        s_fast_last_ret = ESP_ERR_TIMEOUT;
    }
    if(s_stats.end_us == 0) {
        s_stats.end_us = esp_timer_get_time();
    }
    s_collecting = false;
    s_running = false;
    if(s_timer) {
        if(lock_taken) {
            lv_timer_delete(s_timer);
        }
        s_timer = NULL;
    }
    if(lock_taken) {
        bsp_display_unlock();
    }
}

static esp_err_t fade_bench_prepare_snapshot(lv_obj_t *screen)
{
    if(!s_snapshot_enabled) {
        fade_bench_hide_snapshot();
        s_snapshot_last_ret = ESP_OK;
        s_snapshot_last_ok = false;
        s_snapshot_capture_ms10 = 0;
        return ESP_OK;
    }

#if LV_USE_SNAPSHOT
    if(!screen) {
        s_snapshot_last_ret = ESP_ERR_INVALID_ARG;
        s_snapshot_last_ok = false;
        return ESP_OK;
    }

    fade_bench_hide_overlay();
    fade_bench_hide_snapshot();

    int64_t start_us = esp_timer_get_time();
    bool blend_accel_was_enabled = display_blend_accel_enabled();
    if(blend_accel_was_enabled) {
        display_blend_accel_set_enabled(false);
    }

    lv_result_t res = LV_RESULT_INVALID;
    if(s_snapshot_buf) {
        res = lv_snapshot_take_to_draw_buf(screen, LV_COLOR_FORMAT_RGB565, s_snapshot_buf);
    }

    if(res != LV_RESULT_OK) {
        if(s_snapshot_img) {
            lv_image_set_src(s_snapshot_img, NULL);
        }
        if(s_snapshot_buf) {
            lv_draw_buf_destroy(s_snapshot_buf);
            s_snapshot_buf = NULL;
        }

        s_snapshot_buf = lv_snapshot_take(screen, LV_COLOR_FORMAT_RGB565);
        if(!s_snapshot_buf) {
            s_snapshot_last_ret = ESP_ERR_NO_MEM;
            s_snapshot_last_ok = false;
            s_snapshot_capture_ms10 = (uint32_t)((esp_timer_get_time() - start_us + 50) / 100);
            s_snapshot_w = 0;
            s_snapshot_h = 0;
            s_snapshot_bytes = 0;
            goto snapshot_done;
        }
    }

    if(!s_snapshot_img) {
        s_snapshot_img = lv_image_create(screen);
        lv_obj_remove_style_all(s_snapshot_img);
        lv_obj_set_pos(s_snapshot_img, 0, 0);
        lv_obj_clear_flag(s_snapshot_img, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(s_snapshot_img, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_snapshot_img, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_image_opa(s_snapshot_img, LV_OPA_COVER, 0);
    }

    lv_image_set_src(s_snapshot_img, s_snapshot_buf);
    lv_obj_set_pos(s_snapshot_img, 0, 0);
    lv_obj_set_size(s_snapshot_img, (int32_t)s_snapshot_buf->header.w, (int32_t)s_snapshot_buf->header.h);
    lv_obj_clear_flag(s_snapshot_img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_snapshot_img);

    s_snapshot_active = true;
    s_snapshot_last_ok = true;
    s_snapshot_last_ret = ESP_OK;
    s_snapshot_capture_ms10 = (uint32_t)((esp_timer_get_time() - start_us + 50) / 100);
    s_snapshot_w = s_snapshot_buf->header.w;
    s_snapshot_h = s_snapshot_buf->header.h;
    s_snapshot_bytes = s_snapshot_buf->data_size;
snapshot_done:
    if(blend_accel_was_enabled) {
        display_blend_accel_set_enabled(true);
    }
#else
    (void)screen;
    fade_bench_hide_snapshot();
    s_snapshot_last_ret = ESP_ERR_NOT_SUPPORTED;
    s_snapshot_last_ok = false;
    s_snapshot_capture_ms10 = 0;
    s_snapshot_w = 0;
    s_snapshot_h = 0;
    s_snapshot_bytes = 0;
#endif

    return ESP_OK;
}

static void fade_bench_stats_display_event_cb(lv_event_t *event)
{
    if(!s_collecting || s_fast_mode) {
        return;
    }

    lv_event_code_t code = lv_event_get_code(event);
    int64_t now_us = esp_timer_get_time();

    switch(code) {
    case LV_EVENT_REFR_START:
        s_stats.refr_start_us = now_us;
        break;
    case LV_EVENT_REFR_READY:
        if(s_stats.refr_start_us > 0) {
            uint32_t elapsed = (uint32_t)(now_us - s_stats.refr_start_us);
            s_stats.refr_frames++;
            s_stats.refr_sum_us += elapsed;
            if(elapsed > s_stats.refr_max_us) {
                s_stats.refr_max_us = elapsed;
            }
        }
        if(s_stats.last_refr_ready_us > 0) {
            uint32_t interval = (uint32_t)(now_us - s_stats.last_refr_ready_us);
            s_stats.interval_count++;
            s_stats.interval_sum_us += interval;
            if(interval > s_stats.interval_max_us) {
                s_stats.interval_max_us = interval;
            }
        }
        s_stats.last_refr_ready_us = now_us;
        break;
    case LV_EVENT_RENDER_START:
        s_stats.render_start_us = now_us;
        break;
    case LV_EVENT_RENDER_READY:
        if(s_stats.render_start_us > 0) {
            uint32_t elapsed = (uint32_t)(now_us - s_stats.render_start_us);
            s_stats.renders++;
            s_stats.render_sum_us += elapsed;
            if(elapsed > s_stats.render_max_us) {
                s_stats.render_max_us = elapsed;
            }
        }
        break;
    case LV_EVENT_FLUSH_START:
    case LV_EVENT_FLUSH_WAIT_START:
        s_stats.flush_start_us = now_us;
        break;
    case LV_EVENT_FLUSH_FINISH:
    case LV_EVENT_FLUSH_WAIT_FINISH:
        if(s_stats.flush_start_us > 0) {
            uint32_t elapsed = (uint32_t)(now_us - s_stats.flush_start_us);
            s_stats.flushes++;
            s_stats.flush_sum_us += elapsed;
            if(elapsed > s_stats.flush_max_us) {
                s_stats.flush_max_us = elapsed;
            }
        }
        break;
    default:
        break;
    }
}

static void fade_bench_register_stats_cb(void)
{
    if(s_event_cb_registered) {
        return;
    }

    lv_display_t *display = lv_display_get_default();
    if(!display) {
        return;
    }

    lv_display_add_event_cb(display, fade_bench_stats_display_event_cb, LV_EVENT_ALL, NULL);
    s_event_cb_registered = true;
}

static uint8_t ease_triangle_opa(uint32_t elapsed)
{
    uint32_t half = FADE_BENCH_DURATION_MS / 2U;
    uint32_t pos = elapsed <= half ? elapsed : (FADE_BENCH_DURATION_MS - elapsed);
    if(pos > half) {
        pos = half;
    }

    uint32_t opa = (pos * FADE_BENCH_MAX_OPA + half / 2U) / half;
    if(opa > FADE_BENCH_MAX_OPA) {
        opa = FADE_BENCH_MAX_OPA;
    }
    return (uint8_t)opa;
}

static void fade_bench_make_white_lut(uint8_t opa, uint8_t *lut5, uint8_t *lut6)
{
    for(uint32_t i = 0; i < 32U; ++i) {
        lut5[i] = (uint8_t)(i + ((31U - i) * opa + 127U) / 255U);
    }

    for(uint32_t i = 0; i < 64U; ++i) {
        lut6[i] = (uint8_t)(i + ((63U - i) * opa + 127U) / 255U);
    }
}

static void fade_bench_blend_rgb565_to_white(const uint16_t *src, uint16_t *dst, size_t pixels, uint8_t opa)
{
    if(!src || !dst || pixels == 0) {
        return;
    }

    if(opa == 0) {
        if(dst != src) {
            memcpy(dst, src, pixels * sizeof(uint16_t));
        }
        return;
    }

    if(opa >= LV_OPA_MAX) {
        for(size_t i = 0; i < pixels; ++i) {
            dst[i] = 0xffffU;
        }
        return;
    }

    uint8_t lut5[32];
    uint8_t lut6[64];
    fade_bench_make_white_lut(opa, lut5, lut6);

    for(size_t i = 0; i < pixels; ++i) {
        uint16_t p = src[i];
        dst[i] = (uint16_t)((uint16_t)lut5[p >> 11] << 11) |
                 (uint16_t)((uint16_t)lut6[(p >> 5) & 0x3fU] << 5) |
                 (uint16_t)lut5[p & 0x1fU];
    }
}

#if FADE_BENCH_FAST_DUMMY_DRAW_SUPPORTED
static void fade_bench_fast_worker_task(void *arg)
{
    (void)arg;

    for(;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if(s_fast_worker_stop) {
            break;
        }

        fade_bench_fast_job_t job = s_fast_worker_job;
        fade_bench_blend_rgb565_to_white(job.src + job.offset,
                                         job.dst + job.offset,
                                         job.pixels,
                                         job.opa);

        TaskHandle_t owner = s_fast_task;
        if(owner) {
            xTaskNotifyGive(owner);
        }
    }

    s_fast_worker_task = NULL;
    vTaskDelete(NULL);
}

static void fade_bench_fast_start_worker(void)
{
    s_fast_parallel_ready = false;
    s_fast_parallel_frames = 0;
    s_fast_parallel_timeouts = 0;
    s_fast_worker_stop = false;
    s_fast_worker_task = NULL;

#if FADE_BENCH_FAST_PARALLEL
    BaseType_t ret = xTaskCreatePinnedToCore(fade_bench_fast_worker_task,
                                             "fade_mix",
                                             4096,
                                             NULL,
                                             6,
                                             &s_fast_worker_task,
                                             FADE_BENCH_FAST_WORKER_CORE);
    s_fast_parallel_ready = (ret == pdPASS);
#endif
}

static void fade_bench_fast_stop_worker(void)
{
#if FADE_BENCH_FAST_PARALLEL
    TaskHandle_t worker = s_fast_worker_task;
    if(worker) {
        s_fast_worker_stop = true;
        xTaskNotifyGive(worker);
        for(uint32_t i = 0; i < 20U && s_fast_worker_task; ++i) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }
#endif
    s_fast_parallel_ready = false;
}

static esp_err_t fade_bench_fast_blend_frame(const uint16_t *src,
                                             uint16_t *dst,
                                             size_t pixels,
                                             uint8_t opa,
                                             bool *cpu_written)
{
    if(cpu_written) {
        *cpu_written = true;
    }

    if(s_fast_try_ppa && s_fast_hor_res > 0 && s_fast_ver_res > 0) {
        esp_err_t ret = display_blend_accel_blend_rgb565_to_white(src,
                                                                  dst,
                                                                  s_fast_fb_size,
                                                                  s_fast_hor_res,
                                                                  s_fast_ver_res,
                                                                  opa);
        s_fast_ppa_last_ret = ret;
        if(ret == ESP_OK) {
            s_fast_ppa_frames++;
            if(cpu_written) {
                *cpu_written = false;
            }
            return ESP_OK;
        }

        s_fast_ppa_fallbacks++;
    }

#if FADE_BENCH_FAST_PARALLEL
    if(s_fast_worker_task && s_fast_hor_res > 0 && s_fast_ver_res > 1) {
        size_t split = ((size_t)s_fast_ver_res / 2U) * (size_t)s_fast_hor_res;
        if(split > 0 && split < pixels) {
            (void)ulTaskNotifyTake(pdTRUE, 0);
            s_fast_worker_job = (fade_bench_fast_job_t) {
                .src = src,
                .dst = dst,
                .offset = split,
                .pixels = pixels - split,
                .opa = opa,
            };
            xTaskNotifyGive(s_fast_worker_task);

            fade_bench_blend_rgb565_to_white(src, dst, split, opa);
            if(ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(FADE_BENCH_FAST_WORKER_TIMEOUT_MS)) == 0) {
                s_fast_parallel_timeouts++;
                return ESP_ERR_TIMEOUT;
            }

            s_fast_parallel_frames++;
            return ESP_OK;
        }
    }
#endif

    fade_bench_blend_rgb565_to_white(src, dst, pixels, opa);
    return ESP_OK;
}
#endif

static void fade_bench_stats_add_fast_frame(int64_t frame_start_us,
                                            int64_t render_start_us,
                                            int64_t render_end_us,
                                            int64_t flush_start_us,
                                            int64_t flush_end_us)
{
    uint32_t refr_us = (uint32_t)(flush_end_us - frame_start_us);
    uint32_t render_us = (uint32_t)(render_end_us - render_start_us);
    uint32_t flush_us = (uint32_t)(flush_end_us - flush_start_us);

    s_stats.refr_frames++;
    s_stats.refr_sum_us += refr_us;
    if(refr_us > s_stats.refr_max_us) {
        s_stats.refr_max_us = refr_us;
    }

    s_stats.renders++;
    s_stats.render_sum_us += render_us;
    if(render_us > s_stats.render_max_us) {
        s_stats.render_max_us = render_us;
    }

    s_stats.flushes++;
    s_stats.flush_sum_us += flush_us;
    if(flush_us > s_stats.flush_max_us) {
        s_stats.flush_max_us = flush_us;
    }

    if(s_stats.last_refr_ready_us > 0) {
        uint32_t interval = (uint32_t)(flush_end_us - s_stats.last_refr_ready_us);
        s_stats.interval_count++;
        s_stats.interval_sum_us += interval;
        if(interval > s_stats.interval_max_us) {
            s_stats.interval_max_us = interval;
        }
    }
    s_stats.last_refr_ready_us = flush_end_us;
}

static void fade_bench_fast_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    if(!s_running || !s_fast_mode || !s_fast_base_fb || !s_fast_out_fb[0] || !s_fast_out_fb[1]) {
        return;
    }

    uint32_t now = lv_tick_get();
    uint32_t elapsed = now - s_started_ms;
    if(elapsed >= FADE_BENCH_DURATION_MS) {
        fade_bench_end_animation();
        return;
    }

    uint16_t *dst = (uint16_t *)s_fast_out_fb[s_fast_out_idx & 1U];
    const uint16_t *src = (const uint16_t *)s_fast_base_fb;
    s_fast_out_idx++;

    uint8_t opa = ease_triangle_opa(elapsed);
    size_t pixels = (s_fast_color_bytes == 0) ? 0 : (s_fast_fb_size / s_fast_color_bytes);
    int64_t frame_start_us = esp_timer_get_time();
    int64_t render_start_us = frame_start_us;
    fade_bench_blend_rgb565_to_white(src, dst, pixels, opa);
    int64_t render_end_us = esp_timer_get_time();

    int64_t flush_start_us = render_end_us;
    esp_err_t ret = esp_cache_msync(dst,
                                    s_fast_fb_size,
                                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    if(ret == ESP_OK) {
        ret = esp_lv_adapter_dummy_draw_blit(s_fast_display,
                                             0,
                                             0,
                                             s_fast_hor_res,
                                             s_fast_ver_res,
                                             dst,
                                             true);
    }
    int64_t flush_end_us = esp_timer_get_time();

    s_fast_last_ret = ret;
    fade_bench_stats_add_fast_frame(frame_start_us, render_start_us, render_end_us, flush_start_us, flush_end_us);
    s_frames++;

    if(ret != ESP_OK) {
        fade_bench_end_animation();
    }
}

#if FADE_BENCH_FAST_DUMMY_DRAW_SUPPORTED
static void fade_bench_fast_task(void *arg)
{
    (void)arg;

    s_fast_task = xTaskGetCurrentTaskHandle();
    fade_bench_fast_start_worker();

    while(s_running && s_fast_mode) {
        int64_t now_us = esp_timer_get_time();
        uint32_t elapsed = (uint32_t)((now_us - s_stats.start_us) / 1000LL);
        if(elapsed >= FADE_BENCH_DURATION_MS) {
            break;
        }

        if(!s_fast_display || !s_fast_base_fb || !s_fast_out_fb[0] || !s_fast_out_fb[1]) {
            s_fast_last_ret = ESP_ERR_INVALID_STATE;
            break;
        }

        uint16_t *dst = (uint16_t *)s_fast_out_fb[s_fast_out_idx & 1U];
        const uint16_t *src = (const uint16_t *)s_fast_base_fb;
        s_fast_out_idx++;

        uint8_t opa = ease_triangle_opa(elapsed);
        size_t pixels = (s_fast_color_bytes == 0) ? 0 : (s_fast_fb_size / s_fast_color_bytes);
        int64_t frame_start_us = esp_timer_get_time();
        int64_t render_start_us = frame_start_us;
        bool cpu_written = true;
        esp_err_t ret = fade_bench_fast_blend_frame(src, dst, pixels, opa, &cpu_written);
        int64_t render_end_us = esp_timer_get_time();

        int64_t flush_start_us = render_end_us;
        if(ret == ESP_OK && cpu_written) {
            ret = esp_cache_msync(dst,
                                  s_fast_fb_size,
                                  ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
        }
        if(ret == ESP_OK) {
            ret = esp_lv_adapter_dummy_draw_blit(s_fast_display,
                                                 0,
                                                 0,
                                                 s_fast_hor_res,
                                                 s_fast_ver_res,
                                                 dst,
                                                 true);
        }
        int64_t flush_end_us = esp_timer_get_time();

        s_fast_last_ret = ret;
        fade_bench_stats_add_fast_frame(frame_start_us, render_start_us, render_end_us, flush_start_us, flush_end_us);
        s_frames++;

        if(ret != ESP_OK) {
            break;
        }
    }

    fade_bench_fast_stop_worker();
    fade_bench_end_animation();
    s_fast_task = NULL;
    vTaskDelete(NULL);
}
#endif

static void fade_bench_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    if(s_fast_mode) {
        fade_bench_fast_timer_cb(timer);
        return;
    }

    if(!s_overlay || !s_running) {
        return;
    }

    uint32_t now = lv_tick_get();
    uint32_t elapsed = now - s_started_ms;
    if(elapsed >= FADE_BENCH_DURATION_MS) {
        fade_bench_end_animation();
        return;
    }

    lv_obj_clear_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_opa(s_overlay, ease_triangle_opa(elapsed), 0);
    lv_obj_invalidate(s_overlay);
    s_frames++;
}

esp_err_t fade_bench_start(void)
{
    esp_err_t ret = bsp_display_lock(1000);
    if(ret != ESP_OK) {
        return ret;
    }

    lv_obj_t *screen = lv_screen_active();
    if(!screen) {
        bsp_display_unlock();
        return ESP_ERR_INVALID_STATE;
    }

    fade_bench_register_stats_cb();
    s_fast_mode = false;
    s_last_run_fast = false;
    s_last_run_ppa = false;
    s_fast_try_ppa = false;
    fade_bench_prepare_snapshot(screen);

    if(!s_overlay) {
        s_overlay = lv_obj_create(screen);
        lv_obj_remove_style_all(s_overlay);
        lv_obj_set_size(s_overlay, lv_pct(100), lv_pct(100));
        lv_obj_set_pos(s_overlay, 0, 0);
        lv_obj_set_style_bg_color(s_overlay, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(s_overlay, LV_OPA_TRANSP, 0);
        lv_obj_clear_flag(s_overlay, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(s_overlay, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_move_foreground(s_overlay);
    lv_obj_clear_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_opa(s_overlay, LV_OPA_TRANSP, 0);

    if(s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }

    s_started_ms = lv_tick_get();
    s_frames = 0;
    s_running = true;
    fade_bench_stats_reset();
    s_timer = lv_timer_create(fade_bench_timer_cb, FADE_BENCH_PERIOD_MS, NULL);
    if(!s_timer) {
        s_running = false;
        fade_bench_hide_overlay();
        fade_bench_hide_snapshot();
        bsp_display_unlock();
        return ESP_ERR_NO_MEM;
    }

    bsp_display_unlock();
    return ESP_OK;
}

static esp_err_t fade_bench_start_fast_common(bool use_ppa)
{
#if !FADE_BENCH_FAST_DUMMY_DRAW_SUPPORTED
    s_last_run_fast = true;
    s_last_run_ppa = use_ppa;
    s_fast_last_ret = ESP_ERR_NOT_SUPPORTED;
    s_fast_ppa_last_ret = use_ppa ? ESP_ERR_NOT_SUPPORTED : s_fast_ppa_last_ret;
    return ESP_ERR_NOT_SUPPORTED;
#else
    esp_err_t ret = bsp_display_lock(1000);
    if(ret != ESP_OK) {
        return ret;
    }

    lv_display_t *display = lv_display_get_default();
    lv_obj_t *screen = lv_screen_active();
    if(!display || !screen) {
        bsp_display_unlock();
        return ESP_ERR_INVALID_STATE;
    }

    void *front_fb = NULL;
    void *back_fb = NULL;
    void *spare_fb = NULL;
    size_t frame_buffer_size = 0;
    uint16_t hor_res = 0;
    uint16_t ver_res = 0;
    uint8_t color_bytes = 0;

    ret = esp_lv_adapter_get_dummy_draw_frame_buffers(display,
                                                      &front_fb,
                                                      &back_fb,
                                                      &spare_fb,
                                                      &frame_buffer_size,
                                                      &hor_res,
                                                      &ver_res,
                                                      &color_bytes);
    if(ret != ESP_OK) {
        bsp_display_unlock();
        return ret;
    }

    if(!front_fb || !back_fb || !spare_fb || frame_buffer_size == 0 ||
            hor_res == 0 || ver_res == 0 || color_bytes != sizeof(uint16_t)) {
        bsp_display_unlock();
        return ESP_ERR_NOT_SUPPORTED;
    }

    fade_bench_register_stats_cb();
    fade_bench_hide_overlay();
    fade_bench_hide_snapshot();

    if(s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }

    ret = esp_lv_adapter_set_dummy_draw(display, true);
    if(ret != ESP_OK) {
        bsp_display_unlock();
        return ret;
    }

    s_fast_mode = true;
    s_fast_dummy_active = true;
    s_last_run_fast = true;
    s_last_run_ppa = use_ppa;
    s_fast_try_ppa = use_ppa;
    s_fast_display = display;
    s_fast_base_fb = front_fb;
    s_fast_out_fb[0] = back_fb;
    s_fast_out_fb[1] = spare_fb;
    s_fast_fb_size = frame_buffer_size;
    s_fast_hor_res = hor_res;
    s_fast_ver_res = ver_res;
    s_fast_color_bytes = color_bytes;
    s_fast_out_idx = 0;
    s_fast_last_ret = ESP_OK;
    s_fast_ppa_frames = 0;
    s_fast_ppa_fallbacks = 0;
    s_fast_ppa_last_ret = use_ppa ? ESP_OK : ESP_ERR_NOT_SUPPORTED;

    s_started_ms = lv_tick_get();
    s_frames = 0;
    s_running = true;
    fade_bench_stats_reset();
#if FADE_BENCH_FAST_PARALLEL
    BaseType_t task_ret = xTaskCreatePinnedToCore(fade_bench_fast_task,
                                                  "fade_fast",
                                                  4096,
                                                  NULL,
                                                  6,
                                                  &s_fast_task,
                                                  FADE_BENCH_FAST_TASK_CORE);
#else
    BaseType_t task_ret = xTaskCreate(fade_bench_fast_task,
                                      "fade_fast",
                                      4096,
                                      NULL,
                                      6,
                                      &s_fast_task);
#endif
    if(task_ret != pdPASS) {
        fade_bench_end_animation();
        bsp_display_unlock();
        return ESP_ERR_NO_MEM;
    }

    bsp_display_unlock();
    return ESP_OK;
#endif
}

esp_err_t fade_bench_start_fast(void)
{
    return fade_bench_start_fast_common(false);
}

esp_err_t fade_bench_start_fast_ppa(void)
{
    return fade_bench_start_fast_common(true);
}

esp_err_t fade_bench_set_snapshot_enabled(bool enabled)
{
    if(enabled && !FADE_BENCH_SNAPSHOT_RUNTIME_SUPPORTED) {
        s_snapshot_enabled = false;
        s_snapshot_last_ok = false;
        s_snapshot_last_ret = ESP_ERR_NOT_SUPPORTED;
        return ESP_ERR_NOT_SUPPORTED;
    }

    s_snapshot_enabled = enabled;
    return ESP_OK;
}

bool fade_bench_running(void)
{
    return s_running;
}

bool fade_bench_snapshot_enabled(void)
{
    return s_snapshot_enabled;
}

void fade_bench_format_status(char *buf, size_t buf_size)
{
    if(!buf || buf_size == 0) {
        return;
    }

    uint32_t elapsed = s_running ? (lv_tick_get() - s_started_ms) : 0;
    int64_t end_us = s_stats.end_us ? s_stats.end_us : esp_timer_get_time();
    uint64_t duration_us = (s_stats.start_us > 0 && end_us > s_stats.start_us) ?
                           (uint64_t)(end_us - s_stats.start_us) : 0;
    uint32_t fps10 = fixed_1dp((uint64_t)s_stats.refr_frames * 1000000ULL, duration_us);
    uint32_t low10 = s_stats.interval_max_us ? fixed_1dp(1000000ULL, s_stats.interval_max_us) : 0;
    uint32_t avg_interval_ms10 = avg_ms_1dp(s_stats.interval_sum_us, s_stats.interval_count);
    uint32_t max_interval_ms10 = (s_stats.interval_max_us + 50U) / 100U;
    uint32_t avg_refr_ms10 = avg_ms_1dp(s_stats.refr_sum_us, s_stats.refr_frames);
    uint32_t max_refr_ms10 = (s_stats.refr_max_us + 50U) / 100U;
    uint32_t avg_render_ms10 = avg_ms_1dp(s_stats.render_sum_us, s_stats.renders);
    uint32_t max_render_ms10 = (s_stats.render_max_us + 50U) / 100U;
    uint32_t avg_flush_ms10 = avg_ms_1dp(s_stats.flush_sum_us, s_stats.flushes);
    uint32_t max_flush_ms10 = (s_stats.flush_max_us + 50U) / 100U;
    const char *mode = s_last_run_ppa ? "ppa" : (s_last_run_fast ? "fast" : "lvgl");

    snprintf(buf,
             buf_size,
             "mode=%s running=%d timer_frames=%lu refr=%lu fps=%lu.%lu low=%lu.%lu interval_ms=%lu.%lu/%lu.%lu refr_ms=%lu.%lu/%lu.%lu render_ms=%lu.%lu/%lu.%lu flush_ms=%lu.%lu/%lu.%lu flushes=%lu elapsed=%lu overlay=%d snapshot_en=%d snapshot_active=%d snapshot_ok=%d snapshot=%lux%lu/%luB capture_ms=%lu.%lu snap_ret=%s fast_fb=%ux%u/%luB fast_parallel=%d/%lu/%lu fast_ppa=%lu/%lu/%s fast_ret=%s",
             mode,
             s_running ? 1 : 0,
             (unsigned long)s_frames,
             (unsigned long)s_stats.refr_frames,
             (unsigned long)(fps10 / 10), (unsigned long)(fps10 % 10),
             (unsigned long)(low10 / 10), (unsigned long)(low10 % 10),
             (unsigned long)(avg_interval_ms10 / 10), (unsigned long)(avg_interval_ms10 % 10),
             (unsigned long)(max_interval_ms10 / 10), (unsigned long)(max_interval_ms10 % 10),
             (unsigned long)(avg_refr_ms10 / 10), (unsigned long)(avg_refr_ms10 % 10),
             (unsigned long)(max_refr_ms10 / 10), (unsigned long)(max_refr_ms10 % 10),
             (unsigned long)(avg_render_ms10 / 10), (unsigned long)(avg_render_ms10 % 10),
             (unsigned long)(max_render_ms10 / 10), (unsigned long)(max_render_ms10 % 10),
             (unsigned long)(avg_flush_ms10 / 10), (unsigned long)(avg_flush_ms10 % 10),
             (unsigned long)(max_flush_ms10 / 10), (unsigned long)(max_flush_ms10 % 10),
             (unsigned long)s_stats.flushes,
             (unsigned long)elapsed,
             s_overlay ? 1 : 0,
             s_snapshot_enabled ? 1 : 0,
             s_snapshot_active ? 1 : 0,
             s_snapshot_last_ok ? 1 : 0,
             (unsigned long)s_snapshot_w,
             (unsigned long)s_snapshot_h,
             (unsigned long)s_snapshot_bytes,
             (unsigned long)(s_snapshot_capture_ms10 / 10),
             (unsigned long)(s_snapshot_capture_ms10 % 10),
             esp_err_to_name(s_snapshot_last_ret),
             (unsigned)s_fast_hor_res,
             (unsigned)s_fast_ver_res,
             (unsigned long)s_fast_fb_size,
             (s_fast_parallel_ready || s_fast_parallel_frames > 0) ? 1 : 0,
             (unsigned long)s_fast_parallel_frames,
             (unsigned long)s_fast_parallel_timeouts,
             (unsigned long)s_fast_ppa_frames,
             (unsigned long)s_fast_ppa_fallbacks,
             esp_err_to_name(s_fast_ppa_last_ret),
             esp_err_to_name(s_fast_last_ret));
}
