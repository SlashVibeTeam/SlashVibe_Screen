#include "slashvibe_ui_runtime.h"

#include "esp_log.h"
#include "esp_lv_adapter_ui.h"
#include <stdatomic.h>
#include <string.h>
#include "bsp/display.h"

#include "display_lifecycle.h"
#include "display_runtime_animation.h"
#include "sv_input.h"
#include "slashvibe_host_display_runtime.h"
#include "slashvibe_ui_tick_policy.h"
#include "slashvibe_ui_fonts.h"

enum {
    /* Direction and CENTER/STOP are emitted as separate physical reports.
     * Drain a small fixed burst so STOP cannot sit behind a slow RGB565 frame,
     * while keeping the LVGL timer callback's work strictly bounded. */
    UI_ACTION_INPUT_DRAIN_MAX = 4,
};

static const char *TAG = "ui_runtime";
static bool s_action_inputs_paused;
static sv_ui_application_t s_application;
static sv_ui_runtime_platform_t s_platform;
static atomic_bool s_configured;
esp_err_t sv_ui_runtime_configure(const sv_ui_application_t *application,
                                 const sv_ui_runtime_platform_t *platform)
{
    if(application == NULL || application->create_page == NULL || platform == NULL ||
       platform->read_activity == NULL || platform->prepare_rendering == NULL ||
       platform->page_created == NULL || platform->start_display_policy == NULL ||
       platform->timers_created == NULL || platform->notify_started == NULL ||
       platform->set_stage == NULL || platform->write_formatted == NULL || platform->ui_period_ms == 0 ||
       (platform->extra_tick != NULL && platform->extra_period_ms == 0)) return ESP_ERR_INVALID_ARG;
    if(atomic_load_explicit(&s_configured, memory_order_acquire)) {
        return s_application.create_page == application->create_page &&
               s_application.handle_input == application->handle_input &&
               s_application.set_overlay_allowed == application->set_overlay_allowed &&
               s_application.pause_page == application->pause_page &&
               s_application.process_debug == application->process_debug &&
               s_application.update_page == application->update_page &&
               s_platform.read_activity == platform->read_activity &&
               s_platform.prepare_rendering == platform->prepare_rendering &&
               s_platform.page_created == platform->page_created &&
               s_platform.start_display_policy == platform->start_display_policy &&
               s_platform.timers_created == platform->timers_created &&
               s_platform.notify_started == platform->notify_started &&
               s_platform.set_stage == platform->set_stage &&
               s_platform.write_formatted == platform->write_formatted &&
               s_platform.ui_period_ms == platform->ui_period_ms &&
               s_platform.extra_tick == platform->extra_tick &&
               s_platform.extra_period_ms == platform->extra_period_ms &&
               s_platform.started_message == platform->started_message
                   ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_application = *application;
    s_platform = *platform;
    atomic_store_explicit(&s_configured, true, memory_order_release);
    return ESP_OK;
}
void sv_ui_runtime_read_activity(sv_ui_activity_t *activity)
{
    if(activity == NULL) return;
    *activity = (sv_ui_activity_t){0};
    if(atomic_load_explicit(&s_configured, memory_order_acquire)) s_platform.read_activity(activity);
}


static bool ui_process_action_input(void)
{
    sv_input_sample_t sample;
    if(!sv_input_take_sample(&sample)) return false;
    if(s_application.handle_input != NULL) {
        (void)s_application.handle_input(&sample);
    }
    slashvibe_action_input_port_acknowledge_processed();
    return true;
}

static void ui_tick_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if(sv_host_display_runtime_process_ui()) return;
    sv_ui_activity_t activity;
    sv_ui_runtime_read_activity(&activity);
    const bool fade_active = activity.fade_active;
    const bool debug_image_visible = activity.image_visible;
    bool paused = sv_ui_tick_should_pause(display_lifecycle_animation_paused(),
                                          activity.ota_active,
                                          debug_image_visible);
    const bool overlay_allowed = !debug_image_visible && display_runtime_overlay_animation_allowed();
    if(s_application.set_overlay_allowed) s_application.set_overlay_allowed(overlay_allowed);
    if(paused && !s_action_inputs_paused && s_application.pause_page) s_application.pause_page();
    s_action_inputs_paused = paused;
    slashvibe_action_input_port_set_ui_ready(!paused);
    if(paused) return;

    if(s_application.process_debug) (void)s_application.process_debug();
    /* Only four inputs per round are allowed, and the original non-blocking polling mechanism is retained. When the frame duration is long, the process of releasing the grip can be handled promptly. */
    for(uint8_t consumed = 0U; consumed < UI_ACTION_INPUT_DRAIN_MAX; ++consumed) {
        if(!ui_process_action_input()) break;
    }

    if(s_application.update_page) s_application.update_page(fade_active, overlay_allowed);
}

static esp_err_t create_timers(void)
{
    lv_timer_t *ui_timer;
    if(s_platform.extra_tick == NULL) s_platform.set_stage("MAIN: create UI timer");
    ui_timer = lv_timer_create(ui_tick_timer_cb, s_platform.ui_period_ms, NULL);
    if(ui_timer == NULL) return ESP_ERR_NO_MEM;
    if(s_platform.extra_tick != NULL && lv_timer_create(s_platform.extra_tick, s_platform.extra_period_ms, NULL) == NULL) {
        lv_timer_delete(ui_timer);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
const char *sv_ui_runtime_started_log_text(void)
{
    return atomic_load_explicit(&s_configured, memory_order_acquire) && s_platform.started_message != NULL ? s_platform.started_message : "UI runtime started";
}
static esp_err_t start_on_ui(const void *argument)
{
    lv_display_t *display = *(lv_display_t *const *)argument;
    s_platform.set_stage("MAIN: lock display for UI");
    esp_err_t ui_lock_ret = bsp_display_lock(-1);
    if(ui_lock_ret != ESP_OK) {
        s_platform.write_formatted("MAIN display lock failed %s", esp_err_to_name(ui_lock_ret));
        ESP_LOGE(TAG, "Display lock failed before UI create: %s", esp_err_to_name(ui_lock_ret));
        return ui_lock_ret;
    }

    s_platform.set_stage("MAIN: display locked");
    s_platform.prepare_rendering(display);
    (void)sv_ui_font_assets_ready();
    s_platform.set_stage("MAIN: clean active screen");
    lv_obj_clean(lv_screen_active());
    if(!s_application.create_page(lv_screen_active())) {
        s_platform.set_stage("MAIN: UI create failed");
        bsp_display_unlock();
        return ESP_FAIL;
    }
    s_platform.page_created(lv_screen_active(), display);
    esp_err_t timer_result = create_timers();
    if(timer_result != ESP_OK) {
        s_platform.set_stage("MAIN: UI timer create failed");
        bsp_display_unlock();
        return timer_result;
    }
    esp_err_t host_display_result = s_platform.start_display_policy(display);
    if(host_display_result != ESP_OK) {
        s_platform.set_stage("MAIN: host display policy unavailable");
        bsp_display_unlock();
        return host_display_result;
    }
    s_action_inputs_paused = display_lifecycle_animation_paused();
    slashvibe_action_input_port_set_ui_ready(!s_action_inputs_paused);
    s_platform.timers_created();
    lv_obj_update_layout(lv_screen_active());
    if(display != NULL) {
        lv_refr_now(display);
    }
    bsp_display_unlock();
    s_platform.set_stage("MAIN: UI unlocked");
    s_platform.notify_started();
    display_lifecycle_finish_boot();
    s_platform.set_stage("MAIN: UI initialized; boot exit requested");

    ESP_LOGI(TAG, "%s", sv_ui_runtime_started_log_text());
    return ESP_OK;
}

esp_err_t sv_ui_runtime_start(lv_display_t *display)
{
    if(!atomic_load_explicit(&s_configured, memory_order_acquire)) return ESP_ERR_INVALID_STATE;
    /* Consistent with the existing startup health limits; the parameters only include the display handle of the entire system's lifecycle. */
    return esp_lv_adapter_execute_ui(start_on_ui, &display, sizeof(display), 20000U, NULL);
}
