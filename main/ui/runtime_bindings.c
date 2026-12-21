#include "runtime_bindings.h"
#if SV_V6_SMOKE
#include "sv_smoke_input.h"
#endif
#include "display_bindings.h"
#include "sv_app.h"
#include "sv_streaming.h"
#include "slashvibe_ui_runtime.h"
#include "slashvibe_draw_memory.h"
#include "slashvibe_perf_tools.h"
#include "fade_bench.h"
#include "usb_debug_image_runtime.h"
#include "usb_device_diag.h"
#include "usb_device_state.h"
#include "usb_ota_session_runtime.h"
#ifndef SLASHVIBE_AURORA_TEST
#define SLASHVIBE_AURORA_TEST 0
#endif
#if SLASHVIBE_AURORA_TEST
#include "aurora_test_control.h"
#endif

static void read_activity(sv_ui_activity_t *activity)
{
    *activity = (sv_ui_activity_t){
        .fade_active = fade_bench_running(),
        .image_visible = usb_debug_image_runtime_is_visible(),
        .ota_active = usb_ota_session_runtime_is_active(),
    };
}
static void prepare_rendering(lv_display_t *display)
{
#if CONFIG_SLASHVIBE_LVGL_COLUMN_TILES
    extern bool sv_lvgl_column_tiles;
    extern void *sv_lvgl_column_tile_display;
    extern uint32_t sv_lvgl_column_min_pixels;
    sv_lvgl_column_tile_display = display;
    sv_lvgl_column_min_pixels = (uint32_t)lv_display_get_horizontal_resolution(display) *
                                (uint32_t)lv_display_get_vertical_resolution(display);
    sv_lvgl_column_tiles = true;
#else
    (void)display;
#endif
    sv_draw_memory_init();
}
static void page_created(lv_obj_t *screen, lv_display_t *display)
{
    sv_perf_overlay_create(screen);
    sv_perf_tools_attach_display(display);
}
static void timers_created(void)
{
    sv_perf_bench_start();
    sv_perf_bench_create_timers();
}
static esp_err_t leave_stream(void)
{
    return sv_streaming_set_mode(false);
}

static bool handle_input(const sv_input_sample_t *sample)
{
#if SV_V6_SMOKE
    if(sv_smoke_input_observe(sample)) return true;
#endif
    /* Physical input is already reported by HostLink. Consume the local copy,
     * except what the application takes over the stream (KEY4). */
    if(sv_streaming_is_active()) {
        if(sv_selected_app.handle_stream_input) {
            (void)sv_selected_app.handle_stream_input(sample, leave_stream);
        }
        return true;
    }
    return sv_selected_app.handle_input && sv_selected_app.handle_input(sample);
}

static void update_page(bool fade_active, bool overlay_allowed)
{
    if(!sv_streaming_is_active() && sv_selected_app.update_page)
        sv_selected_app.update_page(fade_active, overlay_allowed);
}

esp_err_t sv_ui_platform_start(lv_display_t *display)
{
    const sv_ui_application_t application = {
        .create_page = sv_selected_app.create_page,
        .handle_input = handle_input,
        .set_overlay_allowed = sv_selected_app.set_overlay_allowed,
        .pause_page = sv_selected_app.pause_page,
        .process_debug = sv_selected_app.process_debug,
        .update_page = update_page,
    };
    const sv_ui_runtime_platform_t platform = {
        .read_activity = read_activity,
        .prepare_rendering = prepare_rendering,
        .page_created = page_created,
        .start_display_policy = sv_display_platform_start,
        .timers_created = timers_created,
        .notify_started = usb_device_state_notify_ui_runtime_started,
        .set_stage = usb_device_diag_set_stage,
        .write_formatted = usb_device_diag_local,
#if SLASHVIBE_AURORA_TEST
        .ui_period_ms = 50,
        .extra_tick = aurora_test_timer_cb,
        .extra_period_ms = AURORA_TEST_FRAME_PERIOD_MS,
        .started_message = "Aurora test started",
#else
        .ui_period_ms = 15,
        .started_message = "Motion demo started",
#endif
    };
    esp_err_t result = sv_ui_runtime_configure(&application, &platform);
    if(result != ESP_OK) return result;
    return sv_ui_runtime_start(display);
}
