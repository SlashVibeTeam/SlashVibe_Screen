#include "sv_app.h"
#include "sv_hostlink_task_receiver.h"
#include "slashvibe_input_command_runtime.h"
#include "debug.h"
#include "demo_auto_mode.h"
#include "large_dashboard.h"
#include "motion_demo.h"
#include "slashvibe_dashboard_app.h"
#include "slashvibe_plugin_switcher_runtime.h"
#include "slashvibe_voice_aurora_runtime.h"
#include "sv_mic/sv_mic_audio.h"
#include "usb_device_diag.h"

#ifndef SLASHVIBE_AURORA_TEST
#define SLASHVIBE_AURORA_TEST 0
#endif
#if SLASHVIBE_AURORA_TEST
#include "aurora_test_control.h"
#endif

#define USE_LARGE_DASHBOARD CONFIG_SLASHVIBE_LARGE_DASHBOARD_ENABLE
#define UI_USES_LARGE_DASHBOARD (SLASHVIBE_AURORA_TEST || USE_LARGE_DASHBOARD)

#if CONFIG_SLASHVIBE_VOICE_AURORA_ENABLE
static bool s_voice_reconcile_required;
#endif

static bool handle_input(const sv_input_sample_t *sample)
{
    const slashvibe_action_input_t input = sample->input;
    const uint32_t sample_ms = sample->sample_ms;
    uint32_t key = 0U;
#if UI_USES_LARGE_DASHBOARD
    /* While open, the plugin switcher takes the joystick and KEY2-KEY4. */
    if(sv_plugin_switcher_runtime_handle_input(input, lv_tick_get())) {
        demo_auto_mode_stop();
        return true;
    }
#endif
    switch(input) {
    case SLASHVIBE_ACTION_INPUT_NAVIGATE_LEFT: key = LV_KEY_LEFT; break;
    case SLASHVIBE_ACTION_INPUT_NAVIGATE_RIGHT: key = LV_KEY_RIGHT; break;
    case SLASHVIBE_ACTION_INPUT_NAVIGATE_UP: key = LV_KEY_UP; break;
    case SLASHVIBE_ACTION_INPUT_NAVIGATE_DOWN: key = LV_KEY_DOWN; break;
    case SLASHVIBE_ACTION_INPUT_KEY4_DOWN:
        /* KEY4 never confirms a Waiting answer. It ends a Mac session through
         * RETURN, then opens the plugin switcher when the host listed plugins;
         * without a catalog the host keeps its own KEY4 route. */
#if UI_USES_LARGE_DASHBOARD
        (void)large_dashboard_handle_source_switch();
        if(sv_plugin_switcher_runtime_available(lv_tick_get())) {
            demo_auto_mode_stop();
            large_dashboard_cancel_held_inputs();
            return sv_plugin_switcher_runtime_open(lv_tick_get());
        }
#endif
        return false;
    case SLASHVIBE_ACTION_INPUT_KEY3_DOWN:
#if UI_USES_LARGE_DASHBOARD
        return large_dashboard_handle_skip();
#else
        return false;
#endif
    case SLASHVIBE_ACTION_INPUT_ACTIVATE: key = LV_KEY_ENTER; break;
    case SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP: break;
    case SLASHVIBE_ACTION_INPUT_KEY2_DOWN:
#if UI_USES_LARGE_DASHBOARD
        demo_auto_mode_stop();
        return large_dashboard_handle_send();
#else
        return false;
#endif
    default: return false;
    }

    demo_auto_mode_stop();
#if UI_USES_LARGE_DASHBOARD
    if(input == SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP) {
        large_dashboard_stop_joystick_hold();
    } else if(input >= SLASHVIBE_ACTION_INPUT_NAVIGATE_LEFT &&
              input <= SLASHVIBE_ACTION_INPUT_NAVIGATE_DOWN) {
        (void)large_dashboard_start_joystick_hold_at(key, sample_ms, sample->has_time);
    } else {
        (void)large_dashboard_handle_key(key);
    }
#else
    if(input != SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP) {
        motion_demo_handle_key(key);
    }
#endif
    return true;
}

static void set_overlay_allowed(bool overlay_allowed)
{
#if CONFIG_SLASHVIBE_VOICE_AURORA_ENABLE
    if(!overlay_allowed) {
        s_voice_reconcile_required = true;
        slashvibe_voice_aurora_runtime_set_suppressed(true, lv_tick_get());
    }
#else
    (void)overlay_allowed;
#endif
}

static void update_page(bool fade_active, bool overlay_allowed)
{
    (void)overlay_allowed;
#if UI_USES_LARGE_DASHBOARD
#if CONFIG_SLASHVIBE_VOICE_AURORA_ENABLE
    if(s_voice_reconcile_required && overlay_allowed) {
        s_voice_reconcile_required =
            !sv_dashboard_app_reconcile_host_cards();
    } else {
        sv_dashboard_app_sync_host_cards();
    }
#else
    sv_dashboard_app_sync_host_cards();
#endif
#endif
#if CONFIG_SLASHVIBE_VOICE_AURORA_ENABLE
    /* Feed Beam V87 the RMS/dBFS level from the UI task.
     * The beam shared by P4 and Simulator handles attack, release, and height changes. */
    slashvibe_voice_aurora_runtime_set_audio_level(
        sv_mic_audio_level());
    if(overlay_allowed && !s_voice_reconcile_required) {
        /* Present the latest Host phase before revealing the overlay again. */
        slashvibe_voice_aurora_runtime_set_suppressed(false, lv_tick_get());
    }
#endif
    if(!fade_active) {
#if UI_USES_LARGE_DASHBOARD
        /* Input and Host synchronization above can start motion tracks using
         * lv_tick_get(). Sample the frame clock afterwards so this tick can
         * never predate a track created in the same LVGL callback. */
        sv_dashboard_app_tick(lv_tick_get());
        sv_plugin_switcher_runtime_tick(lv_tick_get());
#else
        motion_demo_tick(lv_tick_get());
#endif

#if !SLASHVIBE_AURORA_TEST
        demo_auto_mode_tick(lv_tick_get());
#endif
    }
}

static bool create_page(lv_obj_t *screen)
{
#if SLASHVIBE_AURORA_TEST
    usb_device_diag_set_stage("MAIN: create aurora test UI");
    if(!sv_dashboard_app_create(screen)) return false;
    aurora_test_create_overlay(screen);
#elif USE_LARGE_DASHBOARD
    usb_device_diag_set_stage("MAIN: create dashboard UI");
#if CONFIG_SLASHVIBE_VOICE_AURORA_ENABLE
    if(!slashvibe_voice_aurora_runtime_init(screen)) return false;
#endif
    if(!sv_dashboard_app_create(screen)) return false;
    /* Optional: without it KEY4 keeps the host's source switching. */
    (void)sv_plugin_switcher_runtime_create(screen);
#if CONFIG_SLASHVIBE_VOICE_AURORA_ENABLE
    /* Shared recording beam is already allocated by init, before first PTT. */
    slashvibe_voice_aurora_runtime_prepare(lv_tick_get());
#endif
#else
    usb_device_diag_set_stage("MAIN: create motion demo UI");
    motion_demo_create(screen);
#endif
    return true;
}

static bool refresh_before_wake(void)
{
#if UI_USES_LARGE_DASHBOARD
    if(!sv_dashboard_app_reconcile_host_cards()) return false;
    large_dashboard_stop_animations();
    sv_dashboard_app_tick(lv_tick_get());
#else
    motion_demo_tick(lv_tick_get());
#endif
    return true;
}

#if UI_USES_LARGE_DASHBOARD
/* KEY4 over a streamed plugin opens the plugin switcher and leaves the stream. */
static bool handle_stream_input(const sv_input_sample_t *sample,
                                esp_err_t (*leave_stream)(void))
{
    if(sample->input != SLASHVIBE_ACTION_INPUT_KEY4_DOWN) return false;
    return sv_plugin_switcher_runtime_open_over_stream(lv_tick_get(), leave_stream);
}
#endif

static void cancel_input(void)
{
#if UI_USES_LARGE_DASHBOARD
    large_dashboard_cancel_held_inputs();
    large_dashboard_stop_animations();
#endif
}

const sv_app_t sv_selected_app = {
    .hostlink = {.receiver = &sv_hostlink_task_receiver, .task_navigation = true},
    .debug_command = sv_dashboard_debug_command,
    .debug_pending = slashvibe_input_command_runtime_has_pending,
    .process_debug = slashvibe_input_command_runtime_process_pending,
    .create_page = create_page,
    .handle_input = handle_input,
    .set_overlay_allowed = set_overlay_allowed,
#if UI_USES_LARGE_DASHBOARD
    .pause_page = large_dashboard_stop_animations,
#endif
    .update_page = update_page,
    .refresh_before_wake = refresh_before_wake,
    .cancel_input = cancel_input,
#if UI_USES_LARGE_DASHBOARD
    .handle_stream_input = handle_stream_input,
    .stream_started = sv_plugin_switcher_runtime_stream_started,
#endif
};
