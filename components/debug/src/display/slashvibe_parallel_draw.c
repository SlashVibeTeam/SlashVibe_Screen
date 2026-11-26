#include "slashvibe_parallel_draw.h"
#include "slashvibe_draw_concurrency.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "src/osal/lv_os_private.h"

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_workers[2];
static unsigned s_worker_count;
static unsigned s_worker_overflow;
static sv_draw_concurrency_t s_stats;
static _Thread_local unsigned s_depth;
static _Thread_local int s_worker = -1;
static uint32_t s_tiles = 2;
static uint32_t s_frame_start;
static uint32_t s_frame_cpu_start[2];
static uint32_t s_worst_frame;
static uint32_t s_worst_cpu[2];
static uint32_t s_frames;
extern bool sv_lvgl_column_tiles;
extern void *sv_lvgl_column_tile_display;
extern uint32_t sv_lvgl_column_min_pixels;
extern _Atomic uint32_t sv_lvgl_column_tiles_used;
static uint32_t s_min_pixels;
static bool s_columns;

lv_result_t __real_lv_thread_init(lv_thread_t *thread, const char *name,
    lv_thread_prio_t priority, void (*function)(void *), size_t stack_size, void *argument);

lv_result_t __wrap_lv_thread_init(lv_thread_t *thread, const char *name,
    lv_thread_prio_t priority, void (*function)(void *), size_t stack_size, void *argument)
{
    lv_result_t result = __real_lv_thread_init(thread, name, priority, function, stack_size, argument);
    if(result == LV_RESULT_OK && name != NULL && strcmp(name, "swdraw") == 0) {
        portENTER_CRITICAL(&s_lock);
        if(s_worker_count < 2) s_workers[s_worker_count++] = thread->xTaskHandle;
        else ++s_worker_overflow;
        portEXIT_CRITICAL(&s_lock);
    }
    return result;
}

void sv_parallel_draw_begin(void)
{
    if(s_depth++ != 0) return;
    TaskHandle_t current = xTaskGetCurrentTaskHandle();
    portENTER_CRITICAL(&s_lock);
    uint32_t now = (uint32_t)esp_timer_get_time();
    if(s_worker < 0) {
        for(unsigned i = 0; i < s_worker_count; ++i) {
            if(s_workers[i] == current) s_worker = (int)i;
        }
    }
    if(s_worker >= 0) sv_draw_concurrency_begin(&s_stats, (unsigned)s_worker, xPortGetCoreID(), now);
    portEXIT_CRITICAL(&s_lock);
}

void sv_parallel_draw_end(void)
{
    if(s_depth == 0 || --s_depth != 0 || s_worker < 0) return;
    portENTER_CRITICAL(&s_lock);
    sv_draw_concurrency_end(&s_stats, (unsigned)s_worker, (uint32_t)esp_timer_get_time());
    portEXIT_CRITICAL(&s_lock);
}

static void read_cpu(uint32_t cpu[2])
{
    /* Registered workers live for the LVGL instance, which lives until reboot.
     * Never query FreeRTOS task state while holding our statistics spinlock. */
    TaskHandle_t workers[2];
    portENTER_CRITICAL(&s_lock);
    memcpy(workers, s_workers, sizeof(workers));
    portEXIT_CRITICAL(&s_lock);
    for(unsigned i = 0; i < 2; ++i) {
        cpu[i] = 0;
        if(workers[i] != NULL) {
            TaskStatus_t status;
            vTaskGetInfo(workers[i], &status, pdFALSE, eInvalid);
            cpu[i] = (uint32_t)status.ulRunTimeCounter;
        }
    }
}

static void refresh_event(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    if(code != LV_EVENT_REFR_START && code != LV_EVENT_REFR_READY) return;
    uint32_t cpu[2];
    read_cpu(cpu);
    uint32_t now = (uint32_t)esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    if(code == LV_EVENT_REFR_START) {
        s_frame_start = now;
        memcpy(s_frame_cpu_start, cpu, sizeof(cpu));
    } else {
        uint32_t elapsed = now - s_frame_start;
        ++s_frames;
        if(elapsed >= s_worst_frame) {
            s_worst_frame = elapsed;
            for(unsigned i = 0; i < 2; ++i) s_worst_cpu[i] = cpu[i] - s_frame_cpu_start[i];
        }
    }
    portEXIT_CRITICAL(&s_lock);
}

void sv_parallel_draw_attach(lv_display_t *display)
{
    uint32_t tiles = lv_display_get_tile_cnt(display);
    portENTER_CRITICAL(&s_lock);
    s_tiles = tiles;
    s_columns = sv_lvgl_column_tiles && sv_lvgl_column_tile_display == display;
    s_min_pixels = sv_lvgl_column_min_pixels;
    portEXIT_CRITICAL(&s_lock);
    lv_display_add_event_cb(display, refresh_event, LV_EVENT_REFR_START, NULL);
    lv_display_add_event_cb(display, refresh_event, LV_EVENT_REFR_READY, NULL);
}

bool sv_parallel_draw_set_tiles(uint32_t count)
{
    /* Called exclusively by the existing UI command queue between refreshes. */
    if(count != 1 && count != 2 && count != 4 && count != 8) return false;
    lv_display_t *display = lv_display_get_default();
    if(display == NULL) return false;
    portENTER_CRITICAL(&s_lock);
    bool busy = s_stats.active_mask != 0;
    portEXIT_CRITICAL(&s_lock);
    if(busy) return false;
    lv_display_set_tile_cnt(display, count);
    portENTER_CRITICAL(&s_lock);
    s_tiles = count;
    s_worst_frame = 0;
    s_worst_cpu[0] = s_worst_cpu[1] = 0;
    portEXIT_CRITICAL(&s_lock);
    return true;
}

bool sv_parallel_draw_set_columns(bool enabled)
{
    /* Same UI-task boundary as set_tiles; workers keep the resulting clip area. */
    lv_display_t *display = lv_display_get_default();
    if(display == NULL) return false;
    portENTER_CRITICAL(&s_lock);
    bool busy = s_stats.active_mask != 0;
    if(!busy) {
        sv_lvgl_column_tile_display = display;
        sv_lvgl_column_tiles = enabled;
        s_columns = enabled;
    }
    portEXIT_CRITICAL(&s_lock);
    return !busy;
}

void sv_parallel_draw_format(char *buffer, size_t size)
{
    uint32_t cpu[2];
    read_cpu(cpu);
    portENTER_CRITICAL(&s_lock);
    sv_draw_concurrency_t stats = s_stats;
    sv_draw_concurrency_advance(&stats, (uint32_t)esp_timer_get_time());
    unsigned tiles = s_tiles, workers = s_worker_count, overflow = s_worker_overflow;
    unsigned columns = s_columns;
    uint32_t min_pixels = s_min_pixels;
    uint32_t column_tiles = atomic_load_explicit(&sv_lvgl_column_tiles_used, memory_order_relaxed);
    uint32_t frames = s_frames, worst = s_worst_frame;
    uint32_t worst_cpu[2] = {s_worst_cpu[0], s_worst_cpu[1]};
    portEXIT_CRITICAL(&s_lock);
    snprintf(buffer, size,
        "SVDBG:UI DRAW tiles=%u columns=%u min_px=%" PRIu32 " workers=%u overflow=%u cpu=%" PRIu32 "/%" PRIu32
        " active=%" PRIu64 "/%" PRIu64 " overlap=%" PRIu64
        " tasks=%" PRIu32 "/%" PRIu32 " cores=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32
        " frames=%" PRIu32 " worst_us=%" PRIu32 " worst_cpu=%" PRIu32 "/%" PRIu32 " column_tiles=%" PRIu32,
        tiles, columns, min_pixels, workers, overflow, cpu[0], cpu[1], stats.active_us[0], stats.active_us[1], stats.overlap_us,
        stats.calls[0], stats.calls[1], stats.core_starts[0][0], stats.core_starts[0][1],
        stats.core_starts[1][0], stats.core_starts[1][1], frames, worst, worst_cpu[0], worst_cpu[1], column_tiles);
}
