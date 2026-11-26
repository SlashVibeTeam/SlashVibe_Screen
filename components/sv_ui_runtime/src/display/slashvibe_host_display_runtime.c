#include "slashvibe_host_display_runtime.h"

#include <stdatomic.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_lv_adapter.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "slashvibe_brightness_runtime.h"

enum {
    HOST_DISPLAY_STACK_BYTES = 3072,
    HOST_DISPLAY_POLL_MS = 50,
    HOST_DISPLAY_PRESENT_TIMEOUT_MS = 200,
};
enum {
    HOST_WORKER_RUNNING = 0,
    HOST_WORKER_PAUSING,
    HOST_WORKER_PAUSED,
    HOST_WORKER_RESUMING,
};

static const char *TAG = "host_display";
static atomic_int s_worker_state = ATOMIC_VAR_INIT(HOST_WORKER_RUNNING);
static atomic_int s_last_error = ATOMIC_VAR_INIT(ESP_OK);
static atomic_bool s_started;
static TaskHandle_t s_monitor;
static StaticTask_t s_monitor_storage;
static StackType_t s_monitor_stack[HOST_DISPLAY_STACK_BYTES / sizeof(StackType_t)];
static lv_display_t *s_display;
static sv_ui_display_ops_t s_ops;
static bool s_blank_requested;
static bool s_seen_known;
static uint32_t s_seen_change;
static bool s_tick_rebase_pending;
static uint32_t s_pause_clock_ms;
static uint32_t s_pause_lv_ms;

static void report_error(const char *operation, esp_err_t result)
{
    if(atomic_exchange_explicit(&s_last_error, result, memory_order_relaxed) != result && result != ESP_OK) {
        ESP_LOGW(TAG, "%s deferred: %s", operation, esp_err_to_name(result));
    }
    (void)operation;
}

static bool display_owner_busy(void)
{
    return s_ops.owner_busy(s_ops.context);
}

static bool host_requests_sleep(sv_ui_display_request_t *snapshot, bool *known)
{
    *snapshot = (sv_ui_display_request_t){0};
    *known = s_ops.read_request(s_ops.context, snapshot);
    return *known && snapshot->asleep;
}

void sv_host_display_runtime_poll_wake(void)
{
    if(!atomic_load_explicit(&s_started, memory_order_acquire)) return;
    if(atomic_load_explicit(&s_worker_state, memory_order_acquire) != HOST_WORKER_PAUSED) return;
    sv_ui_display_request_t snapshot;
    bool known;
    if(host_requests_sleep(&snapshot, &known) && !display_owner_busy()) return;
    int expected = HOST_WORKER_PAUSED;
    if(!atomic_compare_exchange_strong(&s_worker_state, &expected, HOST_WORKER_RESUMING)) return;
    const esp_err_t result = esp_lv_adapter_resume();
    atomic_store_explicit(&s_worker_state,
        result == ESP_OK ? HOST_WORKER_RUNNING : HOST_WORKER_PAUSED, memory_order_release);
    report_error("resume LVGL worker", result);
}

static void host_display_monitor(void *argument)
{
    (void)argument;
    for(;;) {
        sv_host_display_runtime_poll_wake();
        vTaskDelay(pdMS_TO_TICKS(HOST_DISPLAY_POLL_MS));
    }
}

esp_err_t sv_host_display_runtime_start(lv_display_t *display, const sv_ui_display_ops_t *ops)
{
    if(display == NULL || ops == NULL || ops->read_request == NULL ||
       ops->owner_busy == NULL || ops->set_input_barrier == NULL) return ESP_ERR_INVALID_ARG;
    if(atomic_load_explicit(&s_started, memory_order_acquire)) {
        return display == s_display && ops->context == s_ops.context &&
               ops->read_request == s_ops.read_request && ops->owner_busy == s_ops.owner_busy &&
               ops->set_input_barrier == s_ops.set_input_barrier &&
               ops->refresh_before_wake == s_ops.refresh_before_wake &&
               ops->cancel_input == s_ops.cancel_input ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_display = display;
    s_ops = *ops;
    s_monitor = xTaskCreateStatic(host_display_monitor, "host_display",
        HOST_DISPLAY_STACK_BYTES, NULL, 3, s_monitor_stack, &s_monitor_storage);
    if(s_monitor == NULL) return ESP_ERR_NO_MEM;
    atomic_store_explicit(&s_started, true, memory_order_release);
    return ESP_OK;
}

static bool restore_latest_frame(const sv_ui_display_request_t *expected,
                                 bool expected_known)
{
    if(s_ops.refresh_before_wake && !s_ops.refresh_before_wake(s_ops.context)) return false;
    uint64_t fence = 0;
    esp_err_t result = esp_lv_adapter_display_capture_presentation_fence(s_display, &fence);
    if(result != ESP_OK) { report_error("capture wake frame", result); return false; }
    lv_obj_update_layout(lv_screen_active());
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    lv_refr_now(s_display);
    result = esp_lv_adapter_display_wait_presentation_after(s_display, fence, HOST_DISPLAY_PRESENT_TIMEOUT_MS);
    if(result != ESP_OK) { report_error("present wake frame", result); return false; }
    /* Presenting in the waiting state will free up CPU resources; external sources may have already accepted new hibernation intentions or switched contexts.
     * Only screen-off requests should be preserved. At the next UI tick, they should be re-rendered with the current context, and the old frames should not be displayed. */
    sv_ui_display_request_t current;
    bool known;
    if(host_requests_sleep(&current, &known) || display_owner_busy() ||
       known != expected_known || current.source_generation != expected->source_generation ||
       (known && (current.source_id != expected->source_id ||
                  current.changed_ms != expected->changed_ms))) return false;
    result = sv_brightness_runtime_set_host_display_asleep(false);
    if(result != ESP_OK) { report_error("restore backlight", result); return false; }
    s_blank_requested = false;
    report_error("restore display", ESP_OK);
    ESP_LOGI(TAG, "Host display awake: latest frame presented, logical brightness restored");
    return true;
}

bool sv_host_display_runtime_process_ui(void)
{
    if(!atomic_load_explicit(&s_started, memory_order_acquire)) return false;
    if(s_tick_rebase_pending) {
        const uint32_t clock_elapsed = (uint32_t)((uint64_t)esp_timer_get_time() / 1000U) - s_pause_clock_ms;
        const uint32_t lv_elapsed = lv_tick_get() - s_pause_lv_ms;
        const uint32_t missing = clock_elapsed - lv_elapsed;
        if((int32_t)missing > 0) lv_tick_inc(missing);
        s_tick_rebase_pending = false;
    }
    sv_ui_display_request_t snapshot;
    bool known;
    const bool asleep = host_requests_sleep(&snapshot, &known);
    const uint32_t changed = known ? snapshot.changed_ms : 0U;
    s_ops.set_input_barrier(s_ops.context, asleep, changed);
    if(known != s_seen_known || changed != s_seen_change) {
        if(s_ops.cancel_input) s_ops.cancel_input(s_ops.context);
        s_seen_known = known;
        s_seen_change = changed;
    }
    /* Maintenance and initialization are still performed by the original display owner; only the latest host intentions are saved during this process. */
    if(display_owner_busy()) return false;
    if(!asleep) return s_blank_requested && !restore_latest_frame(&snapshot, known);

    s_blank_requested = true;
    const esp_err_t blank = sv_brightness_runtime_set_host_display_asleep(true);
    if(blank != ESP_OK) { report_error("blank backlight", blank); return true; }
    int expected = HOST_WORKER_RUNNING;
    if(atomic_compare_exchange_strong(&s_worker_state, &expected, HOST_WORKER_PAUSING)) {
        s_pause_clock_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000U);
        s_pause_lv_ms = lv_tick_get();
        /* pause supports the worker's own invocation; PAUSING prevents the system from resuming prematurely and causing further pauses. */
        const esp_err_t result = esp_lv_adapter_pause(50);
        s_tick_rebase_pending = result == ESP_OK;
        atomic_store_explicit(&s_worker_state,
            result == ESP_OK ? HOST_WORKER_PAUSED : HOST_WORKER_RUNNING, memory_order_release);
        report_error("pause LVGL worker", result);
        if(result == ESP_OK) ESP_LOGI(TAG, "Host display asleep: backlight blanked, LVGL worker paused");
    }
    return true;
}
