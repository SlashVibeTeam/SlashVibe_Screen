#include "recording_state.h"
#include "host_platform_frame.h"
#include "plugin_store.h"
#include "plugin_switcher_frame.h"
#include "interaction_queue.h"
#include "slashvibe_hostlink.h"
#include "slashvibe_hostlink_plugins.h"
#include "hostlink/ctl1_cdc.h"
#include "hostlink/usb_frame_tx.h"
#include "hostlink/input_report.h"
#include "slashvibe_hostlink_local_navigation.h"

#include <string.h>

#include "esp_log.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define HOSTLINK_MAINTENANCE_STACK_ATTR DRAM_ATTR
#define HOSTLINK_BUFFER_ATTR EXT_RAM_BSS_ATTR
#else
#define HOSTLINK_MAINTENANCE_STACK_ATTR
#define HOSTLINK_BUFFER_ATTR
#endif

#include "bsp/usb_audio.h"
#include "slashvibe_hostlink_device_info.h"
#include "slashvibe_hostlink_freshness.h"
#include "slashvibe_hostlink_navigation.h"
#include "slashvibe_hostlink_interaction_action.h"
#include "slashvibe_hostlink_protocol.h"
#include "slashvibe_hostlink_snapshot.h"
#include "slashvibe_hostlink_snapshot_log.h"
#include "slashvibe_hostlink_settings_config.h"
#include "slashvibe_settings_sync.h"
#include "slashvibe_settings_service.h"
#include "slashvibe_mic_control_runtime.h"
#include "slashvibe_mic_event_router.h"
#include "sv_hostlink_platform.h"
#include "slashvibe_boot_health.h"
#include "slashvibe_utf8.h"
#include "sv_sound_feedback.h"
#include "usb_cdc_runtime.h"
#include "usb_ota_session_runtime.h"

static const char *TAG = "slashvibe_hostlink";

enum {
    HOSTLINK_TX_TIMEOUT_MS = 100,
    HOSTLINK_MAINTENANCE_INTERVAL_MS = 50,
    HOSTLINK_FOCUS_REQUEST_TIMEOUT_MS = 25,
    HOSTLINK_MAINTENANCE_TASK_STACK_BYTES = 4096,
    HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS = 25,
    HOSTLINK_PENDING_CDC_DISCONNECTED = 1U << 0,
    HOSTLINK_PENDING_CDC_TIMED_OUT = 1U << 1,
    HOSTLINK_PENDING_CDC_POWER_CHANGED = 1U << 2,
};

_Static_assert(HOSTLINK_MAINTENANCE_INTERVAL_MS <= 50,
               "interaction queues require a bounded scan cadence");

static slashvibe_hostlink_runtime_stats_t s_stats;
static TaskHandle_t s_maintenance_task;

static sv_recording_state_t s_recording;
static sv_recording_notify_t s_recording_notify;

esp_err_t sv_hostlink_set_recording_listener(sv_recording_notify_t listener)
{
    if(!listener) return ESP_ERR_INVALID_ARG;
    if(s_recording_notify == listener) return ESP_OK;
    if(s_maintenance_task || s_recording_notify) return ESP_ERR_INVALID_STATE;
    s_recording_notify = listener;
    return ESP_OK;
}

static void (*s_metrics_reader)(sv_hostlink_display_metrics_t *);
esp_err_t sv_hostlink_set_display_metrics_reader(void (*reader)(sv_hostlink_display_metrics_t *))
{
    if(reader == NULL) return ESP_ERR_INVALID_ARG;
    if(s_metrics_reader != NULL) return s_metrics_reader == reader ? ESP_OK : ESP_ERR_INVALID_STATE;
    if(s_maintenance_task != NULL) return ESP_ERR_INVALID_STATE;
    s_metrics_reader = reader;
    return ESP_OK;
}

static StaticTask_t s_maintenance_task_state;
static HOSTLINK_MAINTENANCE_STACK_ATTR StackType_t
    s_maintenance_task_stack[
        HOSTLINK_MAINTENANCE_TASK_STACK_BYTES / sizeof(StackType_t)];
static portMUX_TYPE s_stats_mux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE s_session_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_preserve_projection_on_next_hello;
static sv_interaction_queue_t s_interactions;
static uint64_t s_waiting_task;
static uint8_t s_waiting_keys;
static sv_input_reports_t s_reports;
static uint8_t s_physical_up = SV_INPUT_JOYSTICK_UP, s_physical_down = SV_INPUT_JOYSTICK_DOWN;
static bool s_page_presented;
static sv_host_navigation_state_t s_navigation = {
    .current = {.generation = 1, .focus = UINT8_MAX}, .dirty = true,
};
static uint64_t s_session_id;
static bool s_protocol_ready;
static uint32_t s_session_generation = 1U;
static sv_local_navigation_snapshot_t s_local_navigation;
static slashvibe_host_display_state_snapshot_t s_host_display_state = {
    .state = SLASHVIBE_HOST_DISPLAY_UNKNOWN,
};
static slashvibe_host_platform_t s_host_platform;
static bool s_plugin_switcher_open;
/* 0x2E events waiting for the HostLink worker, oldest first. */
#define HOSTLINK_PLUGIN_EVENT_CAPACITY 4U
typedef struct {
    uint8_t event;
    bool cancelled;
    uint8_t reports_ahead;
    uint32_t revision;
    uint32_t id;
    uint32_t generation;
} hostlink_plugin_event_t;
static hostlink_plugin_event_t s_plugin_events[HOSTLINK_PLUGIN_EVENT_CAPACITY];
static uint8_t s_plugin_event_count;
static uint64_t s_host_platform_session_id;
static uint32_t s_host_platform_generation;
static const sv_hostlink_receiver_t *s_receiver;
static const sv_hostlink_task_store_ops_t *s_store;
/* Set by the selected application once at startup, before CDC dispatch. */
static bool s_task_navigation;
static bool s_business_baseline_stale;
static bool s_snapshot_reassembler_initialized;
static slashvibe_hostlink_freshness_t s_freshness;
static StaticSemaphore_t s_snapshot_transaction_mutex_storage;
static SemaphoreHandle_t s_snapshot_transaction_mutex;
static uint32_t s_pending_cdc_transitions;
static bool s_pending_usb_suspended;
static bool s_pending_usb_suspend_seen;
static uint32_t s_pending_usb_power_ms;
static uint32_t s_pending_freshness_actions;
static bool s_protocol_reset_pending;
static bool s_protocol_reset_preserve_projection;
static bool s_settings_reset_pending;

static bool take_snapshot_transaction_mutex(uint32_t timeout_ms)
{
    return s_snapshot_transaction_mutex != NULL &&
           xSemaphoreTake(s_snapshot_transaction_mutex,
                          pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}
#if defined(SLASHVIBE_HOST_TEST)
static bool s_test_maintenance_ready;
#endif

static void reset_protocol_session(bool preserve_projection);
static void finish_pending_protocol_session_reset(void);
static bool complete_pending_protocol_reset_locked(bool terminal_reset_applied);

static void advance_session_generation_locked(void)
{
    s_recording = (sv_recording_state_t){0};
    s_plugin_switcher_open = false;
    if(++s_session_generation == 0U) s_session_generation = 1U;
    ++s_local_navigation.revision;
    s_local_navigation.changed_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000U);
    s_host_display_state = (slashvibe_host_display_state_snapshot_t){
        .state = SLASHVIBE_HOST_DISPLAY_UNKNOWN,
        .session_generation = s_session_generation,
    };
}

static void queue_protocol_session_reset_locked(bool preserve_projection)
{
    if(!s_protocol_reset_pending) advance_session_generation_locked();
    s_protocol_ready = false;
    if(!s_protocol_reset_pending) {
        s_protocol_reset_preserve_projection = preserve_projection;
    } else {
        s_protocol_reset_preserve_projection &= preserve_projection;
    }
    s_protocol_reset_pending = true;
}

static void note_physical_input_admission_failure(void)
{
    taskENTER_CRITICAL(&s_stats_mux);
    s_stats.physical_input_admission_failure_count++;
    taskEXIT_CRITICAL(&s_stats_mux);
}

static uint32_t hostlink_now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void reset_stats(void)
{
    taskENTER_CRITICAL(&s_stats_mux);
    s_stats = (slashvibe_hostlink_runtime_stats_t){0};
    taskEXIT_CRITICAL(&s_stats_mux);
}

static void note_snapshot_result(slashvibe_hostlink_snapshot_result_t result,
                                 uint64_t snapshot_sequence,
                                 uint32_t now_ms)
{
    taskENTER_CRITICAL(&s_stats_mux);
    if(result == SLASHVIBE_HOSTLINK_SNAPSHOT_COMPLETE) {
        s_stats.snapshot_complete_count++;
        s_stats.last_snapshot_sequence = snapshot_sequence;
        s_stats.last_snapshot_ms = now_ms;
    } else if(result == SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_HEADER ||
              result == SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_RANGE) {
        s_stats.snapshot_invalid_frame_count++;
        s_stats.last_error_ms = now_ms;
    } else if(result == SLASHVIBE_HOSTLINK_SNAPSHOT_TOO_LARGE) {
        s_stats.snapshot_too_large_count++;
        s_stats.last_error_ms = now_ms;
    } else if(result == SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_ERROR) {
        s_stats.snapshot_parse_error_count++;
        s_stats.last_error_ms = now_ms;
    }
    taskEXIT_CRITICAL(&s_stats_mux);
}

static void note_tx_result(esp_err_t result)
{
    taskENTER_CRITICAL(&s_stats_mux);
    if(result == ESP_OK) s_stats.tx_report_count++;
    else s_stats.tx_error_count++;
    taskEXIT_CRITICAL(&s_stats_mux);
}

sv_local_navigation_snapshot_t slashvibe_hostlink_local_navigation(void)
{
    taskENTER_CRITICAL(&s_session_mux);
    const sv_local_navigation_snapshot_t snapshot = s_local_navigation;
    taskEXIT_CRITICAL(&s_session_mux);
    return snapshot;
}

static bool host_display_asleep_locked(void)
{
    return s_host_display_state.state == SLASHVIBE_HOST_DISPLAY_ASLEEP &&
        s_host_display_state.session_id == s_session_id &&
        s_host_display_state.session_generation == s_session_generation;
}

/* USB suspend pauses writes but preserves the current binding. */
static bool session_bound_locked(void)
{
    return s_protocol_ready && !s_protocol_reset_pending &&
           !(s_pending_cdc_transitions & (HOSTLINK_PENDING_CDC_DISCONNECTED |
                                          HOSTLINK_PENDING_CDC_TIMED_OUT));
}

static bool port_available_locked(void)
{
    const bool suspended = (s_pending_cdc_transitions & HOSTLINK_PENDING_CDC_POWER_CHANGED)
        ? s_pending_usb_suspended : s_freshness.usb_suspended;
    return session_bound_locked() && !suspended;
}

static bool host_business_admission_ready_locked(void)
{
    return port_available_locked() && !s_business_baseline_stale && !host_display_asleep_locked();
}

void slashvibe_hostlink_other_context(uint64_t task, uint64_t waiting, uint64_t option, bool focused, uint32_t adopted)
{
    taskENTER_CRITICAL(&s_session_mux);
    if(adopted > s_reports.next_round) s_reports.next_round = adopted;
    sv_input_reports_other_context(&s_reports, task, waiting, option, focused);
    taskEXIT_CRITICAL(&s_session_mux);
}

bool slashvibe_hostlink_take_other(sv_other_update_t *update)
{
    taskENTER_CRITICAL(&s_session_mux);
    bool available = update && s_reports.other_dirty;
    if(available) {
        *update = s_reports.other;
        s_reports.other_dirty = false;
    }
    taskEXIT_CRITICAL(&s_session_mux);
    return available;
}

void slashvibe_hostlink_scroll_directions(uint8_t physical_up, uint8_t physical_down)
{
    taskENTER_CRITICAL(&s_session_mux);
    if(physical_up != s_physical_up || physical_down != s_physical_down) {
        sv_input_reports_cancel_scroll(&s_reports);
        s_physical_up = physical_up;
        s_physical_down = physical_down;
    }
    taskEXIT_CRITICAL(&s_session_mux);
}

bool slashvibe_hostlink_observe_input(const sv_input_physical_state_t *sample)
{
    if (!sample) {
        return false;
    }
    const usb_ctl1_platform_t *platform = usb_ctl1_platform();
    bool streaming = platform->streaming_active && platform->streaming_active();
    taskENTER_CRITICAL(&s_session_mux);
    bool known = s_page_presented && !s_navigation.exhausted;
    sv_input_target_t key = {0}, scroll = {0};
    if(!streaming && !s_plugin_switcher_open && known &&
       s_navigation.current.page == SV_HOST_NAVIGATION_DETAIL_PAGE) {
        key.task = s_navigation.current.task_id;
        key.snapshot = s_navigation.current.snapshot_sequence;
        if (s_interactions.open.taken && s_interactions.open.task == key.task) {
            scroll = key;
        } else if (s_waiting_task == key.task && !s_recording.active &&
                   host_business_admission_ready_locked()) {
            key.local_keys = s_waiting_keys;
        }
    }
    uint8_t mapped = sample->direction == s_physical_up ? 1 :
                     sample->direction == s_physical_down ? 2 : 0;
    /* Physical key transitions also reach the host before its wake notification. */
    if(host_display_asleep_locked()) mapped = 0;
    bool kept = sv_input_reports_observe(&s_reports, sample, known, key, mapped, scroll);
    if(!kept || sample->kind == SV_INPUT_SOURCE_LOST) {
        /* A fresh baseline or source loss replaces the entire report queue. */
        for(unsigned i = 0U; i < s_plugin_event_count; ++i) {
            s_plugin_events[i].reports_ahead = 0U;
        }
    }
    bool host_owns_buttons = streaming || scroll.task != 0 ||
                             (s_recording.active && !s_plugin_switcher_open);
    taskEXIT_CRITICAL(&s_session_mux);
    if(!kept) note_physical_input_admission_failure();
    if(s_maintenance_task) xTaskNotifyGive(s_maintenance_task);
    return host_owns_buttons;
}

/* Once the reports through KEY4 have drained, deliver OPENED before later
 * keys, including when the first write failed or USB was suspended. */
static bool plugin_open_precedes_reports_locked(void)
{
    for(unsigned i = 0U; i < s_plugin_event_count; ++i) {
        const hostlink_plugin_event_t *item = &s_plugin_events[i];
        if(item->event == SV_PLUGIN_SWITCHER_EVENT_OPENED &&
           !item->cancelled && !item->reports_ahead) {
            return true;
        }
    }
    return false;
}

static void send_physical_reports(void)
{
    for(unsigned i = 0; i < SV_INPUT_REPORT_CAPACITY; ++i) {
        uint32_t generation = usb_cdc_runtime_connection_generation();
        sv_input_report_t report;
        taskENTER_CRITICAL(&s_session_mux);
        bool pending = port_available_locked() && s_reports.count &&
                       !plugin_open_precedes_reports_locked();
        taskEXIT_CRITICAL(&s_session_mux);
        if(!pending || !take_snapshot_transaction_mutex(HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) return;
        taskENTER_CRITICAL(&s_session_mux);
        bool send = port_available_locked() && !plugin_open_precedes_reports_locked() &&
                    sv_input_reports_pop(&s_reports, &report);
        if(send) {
            for(unsigned j = 0U; j < s_plugin_event_count; ++j) {
                if(s_plugin_events[j].reports_ahead > 0U) {
                    --s_plugin_events[j].reports_ahead;
                }
            }
        }
        taskEXIT_CRITICAL(&s_session_mux);
        if (send) {
            esp_err_t result = sv_usb_frame_write(SV_USB_DEVICE, report.bytes, report.length,
                                                   generation, HOSTLINK_TX_TIMEOUT_MS);
            note_tx_result(result);
            if (result != ESP_OK) {
                taskENTER_CRITICAL(&s_session_mux);
                sv_input_reports_write_failed(&s_reports, &report);
                taskEXIT_CRITICAL(&s_session_mux);
            }
        }
        (void)xSemaphoreGive(s_snapshot_transaction_mutex);
        if(!send) return;
    }
}

void slashvibe_hostlink_navigation_present(uint8_t page, uint8_t focus, uint8_t count,
                                         int32_t scroll_y, uint64_t task_id,
                                         uint64_t snapshot_sequence)
{
    uint32_t now = (uint32_t)((uint64_t)esp_timer_get_time() / 1000U);
    taskENTER_CRITICAL(&s_session_mux);
    if(s_navigation.current.page != page || s_navigation.current.task_id != task_id)
        sv_input_reports_cancel_scroll(&s_reports);
    s_page_presented |= sv_host_navigation_present(&s_navigation, page, focus, count,
                                     scroll_y, task_id, snapshot_sequence, now);
    taskEXIT_CRITICAL(&s_session_mux);
}

bool slashvibe_hostlink_last_presented(sv_host_navigation_context_t *out)
{
    if(out == NULL) return false;
    taskENTER_CRITICAL(&s_session_mux);
    bool available = s_page_presented && !s_navigation.exhausted;
    if(available) *out = s_navigation.current;
    taskEXIT_CRITICAL(&s_session_mux);
    return available;
}

static void retry_pending_navigation(void)
{
    uint32_t generation = usb_cdc_runtime_connection_generation();
    sv_host_navigation_context_t context;
    taskENTER_CRITICAL(&s_session_mux);
    bool needed = port_available_locked() && s_task_navigation && s_page_presented && s_navigation.dirty;
    taskEXIT_CRITICAL(&s_session_mux);
    if(!needed) return;
    if(!s_snapshot_transaction_mutex ||
       xSemaphoreTake(s_snapshot_transaction_mutex, pdMS_TO_TICKS(25)) != pdTRUE)
        return;
    taskENTER_CRITICAL(&s_session_mux);
    needed = port_available_locked() && s_task_navigation && s_page_presented && s_navigation.dirty && !s_navigation.exhausted;
    context = s_navigation.current;
    taskEXIT_CRITICAL(&s_session_mux);
    esp_err_t result = ESP_OK;
    if(needed) {
        uint8_t body[18] = {0x1a, context.page};
        slashvibe_hostlink_write_le64(body + 2, context.task_id);
        slashvibe_hostlink_write_le64(body + 10, context.snapshot_sequence);
        result = sv_usb_frame_write(SV_USB_DEVICE, body, sizeof(body), generation, HOSTLINK_TX_TIMEOUT_MS);
    }
    taskENTER_CRITICAL(&s_session_mux);
    if(needed && result == ESP_OK) sv_host_navigation_sent(&s_navigation, context.generation);
    taskEXIT_CRITICAL(&s_session_mux);
    (void)xSemaphoreGive(s_snapshot_transaction_mutex);
    if(needed) note_tx_result(result);
}

void slashvibe_hostlink_interaction_action_transport_reset(void)
{
    taskENTER_CRITICAL(&s_session_mux);
    s_interactions = (sv_interaction_queue_t){0};
    s_waiting_task = 0;
    s_waiting_keys = 0;
    taskEXIT_CRITICAL(&s_session_mux);
}

void slashvibe_hostlink_waiting_context(uint64_t task_id, uint64_t waiting_id, uint8_t local_keys)
{
    taskENTER_CRITICAL(&s_session_mux);
    s_waiting_task = waiting_id ? task_id : 0;
    s_waiting_keys = local_keys & 6U;
    taskEXIT_CRITICAL(&s_session_mux);
}

bool slashvibe_hostlink_recording_active(void)
{
    taskENTER_CRITICAL(&s_session_mux);
    bool active = s_recording.active;
    taskEXIT_CRITICAL(&s_session_mux);
    return active;
}

static void cancel_open_locked(void)
{
    sv_interaction_cancel(&s_interactions, &s_interactions.open);
    sv_input_reports_cancel_scroll(&s_reports);
}

void slashvibe_hostlink_cancel_open(uint64_t task_id, uint32_t sequence)
{
    taskENTER_CRITICAL(&s_session_mux);
    if (sequence && s_interactions.open.task == task_id &&
        s_interactions.open.sequence == sequence) {
        cancel_open_locked();
    }
    taskEXIT_CRITICAL(&s_session_mux);
}

void slashvibe_hostlink_cancel_selection(uint32_t sequence)
{
    taskENTER_CRITICAL(&s_session_mux);
    if (sequence && s_interactions.selection.sequence == sequence) {
        sv_interaction_cancel(&s_interactions, &s_interactions.selection);
    }
    taskEXIT_CRITICAL(&s_session_mux);
}

bool slashvibe_hostlink_interaction_action_transport_admit(const uint8_t *payload, size_t size)
{
    if(!payload || size < 22 || size > SLASHVIBE_HOSTLINK_INTERACTION_ACTION_PAYLOAD_SIZE) return false;
    uint32_t generation = usb_cdc_runtime_connection_generation();
    uint32_t sequence = slashvibe_hostlink_read_le32(payload + 2);
    uint64_t task = slashvibe_hostlink_read_le64(payload + 6);
    taskENTER_CRITICAL(&s_session_mux);
    if(payload[1] == SLASHVIBE_INTERACTION_ACTION_RETURN_HOST_SESSION) {
        if(s_interactions.open.sequence != sequence || s_interactions.open.task != task) {
            taskEXIT_CRITICAL(&s_session_mux);
            return false;
        }
        unsigned queued = s_interactions.count;
        cancel_open_locked();
        if (queued != s_interactions.count) {
            /* An unsent open was withdrawn. Mac has no handoff to return. */
            taskEXIT_CRITICAL(&s_session_mux);
            return true;
        }
    }
    bool admitted = host_business_admission_ready_locked() &&
        sv_interaction_admit(&s_interactions, payload, size, generation);
    taskEXIT_CRITICAL(&s_session_mux);
    if(!admitted) {
        taskENTER_CRITICAL(&s_stats_mux);
        ++s_stats.interaction_drop_count;
        taskEXIT_CRITICAL(&s_stats_mux);
    } else if (s_maintenance_task) {
        xTaskNotifyGive(s_maintenance_task);
    }
    return admitted;
}

sv_host_open_status_t slashvibe_hostlink_open_status(uint64_t task_id, uint32_t sequence)
{
    taskENTER_CRITICAL(&s_session_mux);
    sv_host_open_status_t status = sv_interaction_open_status(&s_interactions, task_id, sequence);
    taskEXIT_CRITICAL(&s_session_mux);
    return status;
}

bool slashvibe_hostlink_host_controls(uint64_t task_id, uint32_t sequence)
{
    return slashvibe_hostlink_open_status(task_id, sequence) == SV_HOST_OPEN_TAKEN;
}

bool slashvibe_hostlink_take_selection_failure(uint32_t *sequence, bool *missing_round,
                                                bool *unconfirmed)
{
    if(!sequence || !missing_round || !unconfirmed) return false;
    taskENTER_CRITICAL(&s_session_mux);
    bool failed = s_interactions.selection.failed;
    if(failed) {
        *sequence = s_interactions.selection.sequence;
        *missing_round = s_interactions.selection.missing_round;
        *unconfirmed = s_interactions.selection.unconfirmed;
        if (*missing_round && s_reports.other.task == s_interactions.selection.task &&
            s_reports.other.text_round == s_interactions.selection.dictation_round) {
            /* A failed retake must never restore the round rejected by Mac. */
            s_reports.other.text_round = 0;
        }
        sv_interaction_cancel(&s_interactions, &s_interactions.selection);
    }
    taskEXIT_CRITICAL(&s_session_mux);
    return failed;
}

static void interaction_result(const uint8_t *body, size_t size)
{
    if (usb_cdc_runtime_request_generation() != usb_cdc_runtime_connection_generation()) {
        return;
    }
    taskENTER_CRITICAL(&s_session_mux);
    if (port_available_locked()) {
        bool taken = s_interactions.open.taken;
        sv_interaction_result(&s_interactions, body, size);
        if (!taken && s_interactions.open.taken) {
            /* A held local direction must return to CENTER before it can scroll Mac. */
            sv_input_reports_cancel_scroll(&s_reports);
        }
    }
    taskEXIT_CRITICAL(&s_session_mux);
}

static void send_pending_interaction(void)
{
    taskENTER_CRITICAL(&s_session_mux);
    bool queued = s_interactions.count && port_available_locked();
    taskEXIT_CRITICAL(&s_session_mux);
    if(!queued || !take_snapshot_transaction_mutex(HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) return;
    taskENTER_CRITICAL(&s_session_mux);
    sv_pending_interaction_t item;
    if (!port_available_locked() || !sv_interaction_pop(&s_interactions, &item)) {
        taskEXIT_CRITICAL(&s_session_mux);
        (void)xSemaphoreGive(s_snapshot_transaction_mutex);
        return;
    }
    taskEXIT_CRITICAL(&s_session_mux);
    esp_err_t result = sv_usb_frame_write(SV_USB_DEVICE, item.payload, item.length,
                                          item.generation, HOSTLINK_TX_TIMEOUT_MS);
    note_tx_result(result);
    if (result != ESP_OK) {
        taskENTER_CRITICAL(&s_session_mux);
        sv_interaction_write_failed(&s_interactions, &item);
        taskEXIT_CRITICAL(&s_session_mux);
    }
    (void)xSemaphoreGive(s_snapshot_transaction_mutex);
}

static uint32_t device_feature_flags(void)
{
    bool settings_ready = false;
    if(!sv_settings_service_is_ready_with_timeout(
           HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS, &settings_ready)) {
        return 0U;
    }
    bool state_ready = s_receiver != NULL;
    if(s_store != NULL && !s_store->ready(
           HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS, &state_ready)) {
        return 0U;
    }
    uint32_t flags = SLASHVIBE_HOSTLINK_FEATURE_ACK;
    if(settings_ready) {
        flags |= SLASHVIBE_HOSTLINK_FEATURE_CONFIG_SYNC_V2;
    }
    if(s_task_navigation && s_snapshot_reassembler_initialized &&
       s_snapshot_transaction_mutex != NULL &&
       state_ready &&
       (s_store == NULL || s_store->buffers_ready())) {
        flags |= (1UL << 3) | (1UL << 4) | (1UL << 5) | (1UL << 6) | (1UL << 7) |
                 (1UL << 17) | SLASHVIBE_HOSTLINK_FEATURE_DETAIL_V4 |
                 SLASHVIBE_HOSTLINK_FEATURE_CJK_GLYPHS | SLASHVIBE_HOSTLINK_FEATURE_FONT_FALLBACK |
                 SLASHVIBE_HOSTLINK_FEATURE_TOKEN_METRICS_LEGACY | SLASHVIBE_HOSTLINK_FEATURE_TOKEN_METRICS_V1;
#if SLASHVIBE_HOSTLINK_TASK_DETAIL_ENABLED
        flags |= 1UL << 20;
#endif
        flags |= SLASHVIBE_HOSTLINK_FEATURE_VOICE_OVERLAY_V1;
        /* Interaction actions require the same live projection/provider surface. */
        flags |= SLASHVIBE_HOSTLINK_FEATURE_SEMANTIC_ACTIONS |
                 SLASHVIBE_HOSTLINK_FEATURE_OPEN_HOST_SESSION_ACTION |
                 SLASHVIBE_HOSTLINK_FEATURE_RETURN_HOST_SESSION_ACTION |
                 SLASHVIBE_HOSTLINK_FEATURE_SCROLL_V1;
    }
#if defined(SLASHVIBE_HOST_TEST)
    if(s_test_maintenance_ready &&
       slashvibe_mic_control_runtime_is_started() &&
       slashvibe_mic_event_router_is_started()) {
        flags |= SLASHVIBE_HOSTLINK_FEATURE_INPUT_RETURN;
    }
#elif defined(CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE) && CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
    if (slashvibe_mic_control_runtime_is_started()) {
        if (slashvibe_mic_event_router_is_started() && s_maintenance_task != NULL) {
            flags |= SLASHVIBE_HOSTLINK_FEATURE_INPUT_RETURN;
        }
    }
#endif
    if(s_receiver != NULL && s_receiver->limits.capacity > 0U &&
       (s_store == NULL || s_store->pool_ready()) && s_snapshot_reassembler_initialized &&
       s_snapshot_transaction_mutex != NULL &&
       state_ready &&
       (s_store == NULL || s_store->buffers_ready())) {
        flags |= SLASHVIBE_HOSTLINK_FEATURE_TASK_STATE_V5;
    }
    return flags;
}

bool slashvibe_hostlink_read_device_status(sv_hostlink_device_metrics_t *out)
{
    if(!out) return false;
    slashvibe_hostlink_runtime_stats_t stats;
    sv_hostlink_display_metrics_t perf = {0};

    taskENTER_CRITICAL(&s_stats_mux);
    stats = s_stats;
    taskEXIT_CRITICAL(&s_stats_mux);
    if(s_metrics_reader != NULL) s_metrics_reader(&perf);

    uint32_t decode_errors = stats.parse_error_count +
                             stats.snapshot_invalid_frame_count +
                             stats.snapshot_too_large_count +
                             stats.snapshot_parse_error_count;
    *out = (sv_hostlink_device_metrics_t){
        .fps10 = perf.fps10, .avg_ms10 = perf.avg_ms10, .max_ms10 = perf.max_ms10, .low10 = perf.low10,
        .last_snapshot_sequence = stats.last_snapshot_sequence, .free_heap_bytes = esp_get_free_heap_size(),
        .frame_drop_count = stats.physical_input_admission_failure_count + stats.interaction_drop_count,
        .decode_error_count = decode_errors, .uptime_seconds = hostlink_now_ms() / 1000U,
    };
    return true;
}

static void reset_protocol_session_data_locked(void)
{
    if(!slashvibe_hostlink_settings_config_reset_session(
           HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) {
        taskENTER_CRITICAL(&s_session_mux);
        s_settings_reset_pending = true;
        taskEXIT_CRITICAL(&s_session_mux);
    }
    slashvibe_hostlink_interaction_action_transport_reset();
    slashvibe_hostlink_interaction_action_set_host_features(0U);
    slashvibe_hostlink_interaction_action_set_device_features(0U);
    taskENTER_CRITICAL(&s_session_mux);
    advance_session_generation_locked();
    s_navigation.dirty = true;
    s_session_id = 0U;
    s_protocol_ready = false;
    s_plugin_event_count = 0U;
    sv_input_reports_bind(&s_reports, false);
    s_business_baseline_stale = s_store != NULL && s_store->pool_ready();
    s_preserve_projection_on_next_hello = false;
    taskEXIT_CRITICAL(&s_session_mux);
    if(s_receiver != NULL) s_receiver->channel->reset();
    s_snapshot_reassembler_initialized = s_receiver != NULL &&
        (s_receiver->reset == NULL || s_receiver->reset());
}

static void finish_protocol_session_reset(void)
{
    taskENTER_CRITICAL(&s_stats_mux);
    s_stats.protocol_ready = false;
    taskEXIT_CRITICAL(&s_stats_mux);
}

/* Caller holds s_snapshot_transaction_mutex. */
static bool hostlink_apply_freshness_actions(uint32_t actions)
{
    if(s_store != NULL && (actions & SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_MARK_PROJECTION_UNAVAILABLE) != 0U) {
        if(!s_store->mark_unavailable(
               HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) {
            return false;
        }
    }
    if((actions & SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_MARK_POOL_STALE) != 0U &&
       s_store != NULL && s_store->pool_ready()) {
        s_store->mark_stale();
        taskENTER_CRITICAL(&s_session_mux);
        s_business_baseline_stale = true;
        taskEXIT_CRITICAL(&s_session_mux);
    }
    if((actions & SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_RESET_SESSION) != 0U) {
        reset_protocol_session_data_locked();
        if((actions & SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_MARK_PROJECTION_UNAVAILABLE) == 0U) {
            taskENTER_CRITICAL(&s_session_mux);
            s_preserve_projection_on_next_hello = true;
            taskEXIT_CRITICAL(&s_session_mux);
        }
    }
    return true;
}

static void finish_freshness_actions(uint32_t actions)
{
    if((actions & SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_RESET_SESSION) != 0U) {
        finish_protocol_session_reset();
    }
}

static uint32_t consume_pending_cdc_transitions_locked(void)
{
    taskENTER_CRITICAL(&s_session_mux);
    uint32_t pending = s_pending_cdc_transitions;
    s_pending_cdc_transitions = 0U;
    uint32_t actions = SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_NONE;
    if((pending & HOSTLINK_PENDING_CDC_DISCONNECTED) != 0U) {
        actions |= slashvibe_hostlink_freshness_physical_disconnect(&s_freshness);
    }
    if((pending & HOSTLINK_PENDING_CDC_POWER_CHANGED) != 0U &&
       (pending & HOSTLINK_PENDING_CDC_DISCONNECTED) == 0U) {
        if(s_pending_usb_suspend_seen && !s_pending_usb_suspended &&
           !s_freshness.usb_suspended) {
            slashvibe_hostlink_freshness_set_suspended(
                &s_freshness, true, s_pending_usb_power_ms);
        }
        slashvibe_hostlink_freshness_set_suspended(
            &s_freshness, s_pending_usb_suspended, s_pending_usb_power_ms);
    }
    if((pending & (HOSTLINK_PENDING_CDC_POWER_CHANGED |
                   HOSTLINK_PENDING_CDC_DISCONNECTED)) != 0U)
        s_pending_usb_suspend_seen = false;
    s_pending_freshness_actions |= actions;
    taskEXIT_CRITICAL(&s_session_mux);
    return actions;
}

static uint32_t apply_pending_freshness_actions_locked(uint32_t actions)
{
    taskENTER_CRITICAL(&s_session_mux);
    s_pending_freshness_actions |= actions;
    uint32_t pending = s_pending_freshness_actions;
    taskEXIT_CRITICAL(&s_session_mux);
    if(!hostlink_apply_freshness_actions(pending)) return 0U;
    taskENTER_CRITICAL(&s_session_mux);
    s_pending_freshness_actions &= ~pending;
    taskEXIT_CRITICAL(&s_session_mux);
    return pending;
}

static void request_cdc_transition(uint32_t transition)
{
    taskENTER_CRITICAL(&s_session_mux);
    s_pending_cdc_transitions |= transition;
    if((transition & HOSTLINK_PENDING_CDC_DISCONNECTED) != 0U) {
        advance_session_generation_locked();
    }
    taskEXIT_CRITICAL(&s_session_mux);
    if(!take_snapshot_transaction_mutex(HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) {
        return;
    }
    uint32_t actions = consume_pending_cdc_transitions_locked();
    uint32_t applied = apply_pending_freshness_actions_locked(actions);
    (void)xSemaphoreGive(s_snapshot_transaction_mutex);
    finish_freshness_actions(applied);
}

static uint32_t run_maintenance_transaction(bool *ready)
{
    if(!take_snapshot_transaction_mutex(HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) {
        return SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_NONE;
    }
    uint32_t actions = consume_pending_cdc_transitions_locked();
    taskENTER_CRITICAL(&s_session_mux);
    if(ready != NULL) *ready = s_protocol_ready && !s_freshness.usb_suspended;
    taskEXIT_CRITICAL(&s_session_mux);
    uint32_t applied = apply_pending_freshness_actions_locked(actions);
    bool explicit_reset_completed = complete_pending_protocol_reset_locked(
        (applied & SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_RESET_SESSION) != 0U);
    (void)xSemaphoreGive(s_snapshot_transaction_mutex);
    finish_freshness_actions(applied);
    if(explicit_reset_completed) finish_protocol_session_reset();
    return actions;
}

static void retry_settings_session_reset(void)
{
    taskENTER_CRITICAL(&s_session_mux);
    bool reset_pending = s_settings_reset_pending;
    taskEXIT_CRITICAL(&s_session_mux);
    if(reset_pending && slashvibe_hostlink_settings_config_reset_session(0U)) {
        taskENTER_CRITICAL(&s_session_mux);
        s_settings_reset_pending = false;
        taskEXIT_CRITICAL(&s_session_mux);
    }
}

static bool complete_pending_protocol_reset_locked(bool terminal_reset_applied)
{
    taskENTER_CRITICAL(&s_session_mux);
    bool pending = s_protocol_reset_pending;
    bool terminal_reset_pending =
        (s_pending_freshness_actions &
         SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_RESET_SESSION) != 0U;
    if(!pending || (terminal_reset_pending && !terminal_reset_applied)) {
        taskEXIT_CRITICAL(&s_session_mux);
        return false;
    }
    bool preserve_projection = s_protocol_reset_preserve_projection;
    s_protocol_reset_pending = false;
    s_protocol_reset_preserve_projection = false;
    taskEXIT_CRITICAL(&s_session_mux);
    if(terminal_reset_applied) return false;

    reset_protocol_session_data_locked();
    taskENTER_CRITICAL(&s_session_mux);
    if(s_protocol_reset_pending) {
        s_protocol_reset_preserve_projection &= preserve_projection;
    } else {
        s_preserve_projection_on_next_hello = preserve_projection;
    }
    taskEXIT_CRITICAL(&s_session_mux);
    if(s_store != NULL && s_store->pool_ready()) s_store->mark_stale();
    return true;
}

static void finish_pending_protocol_session_reset(void)
{
    if(!take_snapshot_transaction_mutex(HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) {
        return;
    }
    bool completed = complete_pending_protocol_reset_locked(false);
    (void)xSemaphoreGive(s_snapshot_transaction_mutex);
    if(completed) finish_protocol_session_reset();
}

static void reset_protocol_session(bool preserve_projection)
{
    taskENTER_CRITICAL(&s_session_mux);
    queue_protocol_session_reset_locked(preserve_projection);
    taskEXIT_CRITICAL(&s_session_mux);
    finish_pending_protocol_session_reset();
}

static esp_err_t send_session_info(uint64_t session, uint32_t generation)
{
    uint8_t body[11] = {SLASHVIBE_HOSTLINK_OPCODE_DEVICE_INFO};
    slashvibe_hostlink_write_le64(body + 1, session);
    body[9] = 1;
    body[10] = s_receiver ? s_receiver->limits.capacity : 0;
    return sv_usb_frame_write(SV_USB_DEVICE, body, sizeof(body), generation, HOSTLINK_TX_TIMEOUT_MS);
}

static bool bind_session(uint64_t incoming_session, uint16_t host_flags,
                         uint32_t generation)
{
    if(!take_snapshot_transaction_mutex(HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) {
        return false;
    }

    uint32_t transitions = consume_pending_cdc_transitions_locked();
    finish_freshness_actions(apply_pending_freshness_actions_locked(transitions));
    taskENTER_CRITICAL(&s_session_mux);
    const bool same_session = s_protocol_ready && incoming_session == s_session_id;
    taskEXIT_CRITICAL(&s_session_mux);
    if(same_session) {
        const esp_err_t result = send_session_info(incoming_session, generation);
        (void)xSemaphoreGive(s_snapshot_transaction_mutex);
        return result == ESP_OK;
    }

    const uint32_t new_device_flags = device_feature_flags();
    taskENTER_CRITICAL(&s_session_mux);
    const bool preserve_projection = s_preserve_projection_on_next_hello;
    s_preserve_projection_on_next_hello = false;
    uint32_t actions = preserve_projection ?
        slashvibe_hostlink_freshness_protocol_rebind(&s_freshness) :
        slashvibe_hostlink_freshness_new_session(&s_freshness);
    taskEXIT_CRITICAL(&s_session_mux);
    uint32_t applied = apply_pending_freshness_actions_locked(actions);
    if(actions != 0U && applied == 0U) {
        (void)xSemaphoreGive(s_snapshot_transaction_mutex);
        return false;
    }
    (void)complete_pending_protocol_reset_locked(
        (applied & SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_RESET_SESSION) != 0U);
    finish_freshness_actions(applied);

    if(s_store != NULL && s_store->pool_ready() && !preserve_projection) {
        s_store->begin_connection();
    }
    taskENTER_CRITICAL(&s_session_mux);
    s_session_id = incoming_session;
    sv_input_reports_bind(&s_reports, true);
    s_protocol_ready = true;
    taskEXIT_CRITICAL(&s_session_mux);
    slashvibe_hostlink_interaction_action_set_host_features(host_flags);
    slashvibe_hostlink_interaction_action_set_device_features(new_device_flags);
    taskENTER_CRITICAL(&s_stats_mux);
    s_stats.protocol_ready = true;
    taskEXIT_CRITICAL(&s_stats_mux);

    if(send_session_info(incoming_session, generation) != ESP_OK) {
        reset_protocol_session_data_locked();
        finish_protocol_session_reset();
        (void)xSemaphoreGive(s_snapshot_transaction_mutex);
        return false;
    }

    (void)xSemaphoreGive(s_snapshot_transaction_mutex);
    return true;
}

static uint8_t snapshot_rejection(slashvibe_hostlink_snapshot_result_t result, uint8_t code)
{
    if(code == SLASHVIBE_HOSTLINK_NACK_STATE_REVISION_GAP ||
       code == SLASHVIBE_HOSTLINK_NACK_STATE_EPOCH_MISMATCH) return 1;
    if(result == SLASHVIBE_HOSTLINK_SNAPSHOT_TOO_LARGE ||
       code == SLASHVIBE_HOSTLINK_NACK_TASK_CAPACITY_EXCEEDED) return 3;
    if(code == SLASHVIBE_HOSTLINK_NACK_STATE_DIGEST_MISMATCH) return 4;
    return 2;
}

static void receive_snapshot(const uint8_t *data, size_t size, uint32_t generation)
{
    if(size < SLASHVIBE_HOSTLINK_SNAPSHOT_FRAGMENT_HEADER_SIZE ||
       !s_receiver || !s_receiver->channel->feed_hdlc) return;
    uint64_t sequence = slashvibe_hostlink_read_le64(data);
    uint8_t reply[18] = {SLASHVIBE_HOSTLINK_OPCODE_NACK};
    slashvibe_hostlink_write_le64(reply + 1, sequence);
    reply[9] = 2;
    size_t length = 10;
    if(take_snapshot_transaction_mutex(HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) {
        taskENTER_CRITICAL(&s_session_mux);
        bool ready = s_protocol_ready && !s_pending_cdc_transitions && !s_freshness.usb_suspended;
        taskEXIT_CRITICAL(&s_session_mux);
        uint32_t now = hostlink_now_ms();
        if(ready && s_snapshot_reassembler_initialized && (!s_store || s_store->buffers_ready())) {
            sv_hostlink_receive_result_t received = {0};
            slashvibe_hostlink_snapshot_result_t result = s_receiver->channel->feed_hdlc(
                data, (uint16_t)size, now, HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS,
                s_receiver->publish, &received);
            if(received.committed) {
                taskENTER_CRITICAL(&s_session_mux);
                s_business_baseline_stale = s_store && s_store->stale();
                (void)slashvibe_hostlink_freshness_snapshot_published(&s_freshness, now);
                taskEXIT_CRITICAL(&s_session_mux);
            }
            note_snapshot_result(result, received.sequence, now);
            if(received.committed || result == SLASHVIBE_HOSTLINK_SNAPSHOT_DUPLICATE_COMPLETE) {
                reply[0] = SLASHVIBE_HOSTLINK_OPCODE_ACK;
                slashvibe_hostlink_write_le32(reply + 9, received.ack.revision);
                slashvibe_hostlink_write_le32(reply + 13, received.ack.digest);
                reply[17] = received.ack.duplicate;
                length = sizeof(reply);
            } else if(result == SLASHVIBE_HOSTLINK_SNAPSHOT_INCOMPLETE) length = 0;
            else reply[9] = snapshot_rejection(result, received.ack.nack_code);
        } else if(!ready) reply[9] = 1;
        (void)xSemaphoreGive(s_snapshot_transaction_mutex);
    }
    if(length) note_tx_result(sv_usb_frame_write(SV_USB_DEVICE, reply, length, generation, HOSTLINK_TX_TIMEOUT_MS));
}

/* Frames other than a valid macOS or Windows host-platform-v1 are ignored;
 * the Screen then keeps Mac copy. */
static void receive_host_platform(const uint8_t *body, size_t size)
{
    slashvibe_host_platform_t platform;
    if(!slashvibe_host_platform_frame_parse(body, size, &platform)) return;
    taskENTER_CRITICAL(&s_session_mux);
    if(port_available_locked()) {
        s_host_platform = platform;
        s_host_platform_session_id = s_session_id;
        s_host_platform_generation = s_session_generation;
    }
    taskEXIT_CRITICAL(&s_session_mux);
}

slashvibe_host_platform_t slashvibe_hostlink_get_host_platform(void)
{
    taskENTER_CRITICAL(&s_session_mux);
    const bool current = s_protocol_ready && !s_protocol_reset_pending &&
        (s_pending_cdc_transitions & HOSTLINK_PENDING_CDC_DISCONNECTED) == 0U &&
        s_host_platform_session_id == s_session_id &&
        s_host_platform_generation == s_session_generation;
    const slashvibe_host_platform_t platform =
        current ? s_host_platform : SLASHVIBE_HOST_PLATFORM_UNSPECIFIED;
    taskEXIT_CRITICAL(&s_session_mux);
    return platform;
}

/* Locked. Key of the bound session, false when none is bound. */
static bool plugin_store_key_locked(sv_plugin_store_key_t *out)
{
    if(!session_bound_locked()) {
        return false;
    }
    *out = (sv_plugin_store_key_t){.session_id = s_session_id,
                                   .generation = s_session_generation};
    return true;
}

static bool plugin_store_key(sv_plugin_store_key_t *out)
{
    taskENTER_CRITICAL(&s_session_mux);
    const bool bound = plugin_store_key_locked(out);
    taskEXIT_CRITICAL(&s_session_mux);
    return bound;
}

/* CDC reader: plugin-switcher-v1 catalog (0x2C) and thumbnails (0x2D). */
static void receive_plugin_frame(const uint8_t *body, size_t size)
{
    sv_plugin_store_key_t key;
    if(!plugin_store_key(&key)) return;
    uint32_t revision = 0U;
    if(body[0] == SLASHVIBE_HOSTLINK_OPCODE_PLUGIN_CATALOG) {
        /* Acknowledge at once, also while a stream holds the UI: from now on
         * the host leaves KEY4 to the Screen. */
        if(sv_plugin_store_receive_catalog(body, size, key, hostlink_now_ms(), &revision)) {
            (void)slashvibe_hostlink_plugin_switcher_event(
                SV_PLUGIN_SWITCHER_EVENT_CATALOG_ACCEPTED, revision, 0U, key.generation);
        }
    } else {
        sv_plugin_store_receive_thumbnail(body, size, key);
    }
}

bool slashvibe_hostlink_plugin_session_current(uint32_t session_generation)
{
    taskENTER_CRITICAL(&s_session_mux);
    const bool current = session_bound_locked() && session_generation == s_session_generation;
    taskEXIT_CRITICAL(&s_session_mux);
    return current;
}

bool slashvibe_hostlink_plugin_catalog_read(slashvibe_hostlink_plugin_catalog_t *out)
{
    sv_plugin_store_key_t key;
    return out != NULL && plugin_store_key(&key) &&
           sv_plugin_store_read_catalog(out, key, hostlink_now_ms()) &&
           slashvibe_hostlink_plugin_session_current(key.generation);
}

bool slashvibe_hostlink_plugin_thumbnail_copy(uint32_t id, uint32_t *inout_serial,
                                              uint8_t *dst, size_t stride)
{
    sv_plugin_store_key_t key;
    return plugin_store_key(&key) &&
           sv_plugin_store_copy_thumbnail(id, inout_serial, dst, stride, key);
}

void slashvibe_hostlink_plugin_switcher_dismiss(void)
{
    taskENTER_CRITICAL(&s_session_mux);
    s_plugin_switcher_open = false;
    /* Leave the head in place while a write may be in progress. */
    for(unsigned i = 0U; i < s_plugin_event_count; ++i) {
        if(s_plugin_events[i].event == SV_PLUGIN_SWITCHER_EVENT_OPENED) {
            s_plugin_events[i].cancelled = true;
        }
    }
    taskEXIT_CRITICAL(&s_session_mux);
}

static void remove_plugin_event_locked(unsigned index)
{
    --s_plugin_event_count;
    memmove(s_plugin_events + index, s_plugin_events + index + 1U,
            (s_plugin_event_count - index) * sizeof(s_plugin_events[0]));
}

bool slashvibe_hostlink_plugin_switcher_event(sv_plugin_switcher_event_t event,
                                              uint32_t catalog_revision, uint32_t id,
                                              uint32_t session_generation)
{
    const uint32_t generation = usb_cdc_runtime_connection_generation();
    taskENTER_CRITICAL(&s_session_mux);
    const bool queued = session_bound_locked() && session_generation == s_session_generation;
    const bool full = queued && s_plugin_event_count == HOSTLINK_PLUGIN_EVENT_CAPACITY;
    if(full) {
        /* Never replace the in-flight head. Prefer a redundant catalog
         * confirmation to dropping a switcher transition. */
        bool have_catalog = event == SV_PLUGIN_SWITCHER_EVENT_CATALOG_ACCEPTED;
        unsigned discard = 1U;
        for(unsigned i = s_plugin_event_count - 1U; i > 0U; --i) {
            const bool catalog =
                s_plugin_events[i].event == SV_PLUGIN_SWITCHER_EVENT_CATALOG_ACCEPTED;
            if(s_plugin_events[i].cancelled || (catalog && have_catalog)) {
                discard = i;
                break;
            }
            if(catalog) {
                have_catalog = true;
            } else {
                discard = i;
            }
        }
        remove_plugin_event_locked(discard);
    }
    if(queued) {
        if(event != SV_PLUGIN_SWITCHER_EVENT_CATALOG_ACCEPTED) {
            s_plugin_switcher_open = event == SV_PLUGIN_SWITCHER_EVENT_OPENED;
            if(s_plugin_switcher_open) {
                sv_input_reports_cancel_scroll(&s_reports);
            }
        }
        s_plugin_events[s_plugin_event_count++] = (hostlink_plugin_event_t){
            .event = event, .revision = catalog_revision, .id = id, .generation = generation,
            .reports_ahead = (uint8_t)s_reports.count,
        };
    }
    taskEXIT_CRITICAL(&s_session_mux);
    if(full) {
        ESP_LOGW(TAG, "Coalesced pending plugin events");
    }
    if(queued && s_maintenance_task) {
        xTaskNotifyGive(s_maintenance_task);
    }
    return queued;
}

static bool plugin_event_ready_locked(void)
{
    /* The host must see the triggering 0x19 before a 0x2E clears its input gate. */
    return port_available_locked() && s_plugin_event_count > 0U &&
           (s_reports.count == 0U || plugin_open_precedes_reports_locked());
}

/* Only the worker dequeues the head. The transaction mutex serializes
 * session resets with writes. Retry a failed write on the next pass. */
static void send_pending_plugin_events(void)
{
    for(unsigned i = 0U; i < HOSTLINK_PLUGIN_EVENT_CAPACITY; ++i) {
        taskENTER_CRITICAL(&s_session_mux);
        const bool pending = plugin_event_ready_locked();
        taskEXIT_CRITICAL(&s_session_mux);
        if(!pending || !take_snapshot_transaction_mutex(HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) {
            return;
        }
        taskENTER_CRITICAL(&s_session_mux);
        if(!plugin_event_ready_locked()) {
            taskEXIT_CRITICAL(&s_session_mux);
            (void)xSemaphoreGive(s_snapshot_transaction_mutex);
            return;
        }
        const hostlink_plugin_event_t item = s_plugin_events[0];
        if(item.cancelled) {
            remove_plugin_event_locked(0U);
            taskEXIT_CRITICAL(&s_session_mux);
            (void)xSemaphoreGive(s_snapshot_transaction_mutex);
            continue;
        }
        taskEXIT_CRITICAL(&s_session_mux);
        uint8_t bytes[SLASHVIBE_PLUGIN_SWITCHER_EVENT_SIZE];
        slashvibe_plugin_switcher_event_encode(bytes, item.event, item.revision, item.id);
        const esp_err_t result = sv_usb_frame_write(SV_USB_DEVICE, bytes, sizeof(bytes),
                                                    item.generation, HOSTLINK_TX_TIMEOUT_MS);
        note_tx_result(result);
        if(result == ESP_OK || item.generation != usb_cdc_runtime_connection_generation()) {
            taskENTER_CRITICAL(&s_session_mux);
            remove_plugin_event_locked(0U);
            taskEXIT_CRITICAL(&s_session_mux);
        }
        (void)xSemaphoreGive(s_snapshot_transaction_mutex);
        if(result != ESP_OK) {
            return;
        }
    }
}

/* File I/O and its transaction state belong exclusively to the CDC reader. */
static void receive_host_display_state(const uint8_t *body, size_t size)
{
    /* Existing host-display-state-v1 payload on the device HDLC address. */
    if(size != 5 || body[1] != 1 || body[2] > 1 || body[3] || body[4]) return;
    const slashvibe_host_display_state_t state = (slashvibe_host_display_state_t)body[2];
    taskENTER_CRITICAL(&s_session_mux);
    if(port_available_locked() && s_host_display_state.state != state) {
        s_host_display_state = (slashvibe_host_display_state_snapshot_t){
            .state = state, .session_id = s_session_id, .session_generation = s_session_generation,
            .changed_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000U),
        };
    }
    taskEXIT_CRITICAL(&s_session_mux);
}

bool sv_hostlink_recording_binding_current(uint32_t session, uint32_t binding)
{
    taskENTER_CRITICAL(&s_session_mux);
    bool current = port_available_locked() && s_session_generation == session;
    taskEXIT_CRITICAL(&s_session_mux);
    return current && usb_cdc_runtime_connection_generation() == binding;
}

static void receive_recording_state(const uint8_t *body, size_t size)
{
    uint32_t round;
    bool started;
    const uint32_t binding = usb_cdc_runtime_request_generation();
    if(binding != usb_cdc_runtime_connection_generation()) return;
    taskENTER_CRITICAL(&s_session_mux);
    const uint32_t session = s_session_generation;
    bool accepted = port_available_locked() &&
                    sv_recording_accept(&s_recording, body, size, &round, &started);
    taskEXIT_CRITICAL(&s_session_mux);
    if(accepted && s_recording_notify) s_recording_notify(session, binding, round, started);
}

void slashvibe_hostlink_device_frame(const uint8_t *body, size_t size)
{
    if(!body || !size) return;
    uint32_t generation = usb_cdc_runtime_connection_generation();
    if(body[0] == SLASHVIBE_HOSTLINK_OPCODE_HELLO && size == 9) {
        uint64_t session = slashvibe_hostlink_read_le64(body + 1);
        if(session) (void)bind_session(session, SLASHVIBE_HOSTLINK_HOST_FEATURE_SEMANTIC_ACTIONS |
            SLASHVIBE_HOSTLINK_HOST_FEATURE_OPEN_HOST_SESSION_ACTION |
            SLASHVIBE_HOSTLINK_HOST_FEATURE_RETURN_HOST_SESSION_ACTION, generation);
    } else if(body[0] == SLASHVIBE_HOSTLINK_OPCODE_HOST_DISPLAY_STATE) {
        receive_host_display_state(body, size);
    } else if(body[0] == SLASHVIBE_HOSTLINK_OPCODE_RECORDING_STATE) {
        receive_recording_state(body, size);
    } else if(body[0] == SLASHVIBE_HOSTLINK_OPCODE_HOST_PLATFORM) {
        receive_host_platform(body, size);
    } else if(body[0] == SLASHVIBE_HOSTLINK_OPCODE_PLUGIN_CATALOG ||
              body[0] == SLASHVIBE_HOSTLINK_OPCODE_PLUGIN_THUMBNAIL) {
        receive_plugin_frame(body, size);
    } else if(body[0] == 0x29) {
        taskENTER_CRITICAL(&s_session_mux);
        if(port_available_locked()) sv_input_reports_other_result(&s_reports, body, size);
        taskEXIT_CRITICAL(&s_session_mux);
    } else if(body[0] == 0x28) {
        interaction_result(body, size);
    } else if(body[0] == SLASHVIBE_HOSTLINK_OPCODE_DISPLAY_SNAPSHOT_FRAME) {
        receive_snapshot(body + 1, size - 1, generation);
    }
}

static void hostlink_maintenance_task(void *arg)
{
    (void)arg;
    while(1) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(HOSTLINK_MAINTENANCE_INTERVAL_MS));
        bool ready = false;
        uint32_t actions = run_maintenance_transaction(&ready);
        retry_settings_session_reset();
        if((actions & SLASHVIBE_HOSTLINK_FRESHNESS_ACTION_RESET_SESSION) != 0U) {
            ESP_LOGW(TAG, "HostLink session invalidated");
            usb_cdc_runtime_notify_hostlink_timeout();
            continue;
        }
        send_physical_reports();
        if(ready) {
            retry_pending_navigation();
            send_pending_interaction();
            send_pending_plugin_events();
        }
    }
}

static slashvibe_hostlink_focus_shift_result_t
request_projection_focus(uint64_t current_task_id,
                                          int8_t direction,
                                          uint64_t *out_target_task_id, bool absolute, const sv_task_read_state_t *reading,
                                          slashvibe_hostlink_cards_reader_t reader, void *reader_ctx)
{
    if(out_target_task_id != NULL) *out_target_task_id = 0U;
    if(current_task_id == 0U || out_target_task_id == NULL ||
       (!absolute && direction != -1 && direction != 1) ||
       !take_snapshot_transaction_mutex(HOSTLINK_FOCUS_REQUEST_TIMEOUT_MS)) {
        return SLASHVIBE_HOSTLINK_FOCUS_SHIFT_UNAVAILABLE;
    }

    slashvibe_hostlink_focus_shift_result_t result =
        SLASHVIBE_HOSTLINK_FOCUS_SHIFT_UNAVAILABLE;
    taskENTER_CRITICAL(&s_session_mux);
    bool session_ready = host_business_admission_ready_locked();
    taskEXIT_CRITICAL(&s_session_mux);
    if(session_ready && s_store != NULL) {
        result = s_store->focus(current_task_id, direction, absolute, reading, out_target_task_id,
                                   reader, reader_ctx, HOSTLINK_FOCUS_REQUEST_TIMEOUT_MS);
    }
    (void)xSemaphoreGive(s_snapshot_transaction_mutex);
    return result;
}

slashvibe_hostlink_focus_shift_result_t slashvibe_hostlink_shift_projection_focus(
    uint64_t current_task_id, int8_t direction, uint64_t *out_target_task_id)
{
    return request_projection_focus(current_task_id, direction, out_target_task_id, false, NULL, NULL, NULL);
}

bool slashvibe_hostlink_select_projection_focus(uint64_t task_id, const sv_task_read_state_t *reading,
    slashvibe_hostlink_cards_reader_t reader, void *reader_ctx)
{
    uint64_t target = 0U;
    if(reader == NULL) return false;
    return request_projection_focus(task_id, 0, &target, true, reading, reader, reader_ctx) ==
           SLASHVIBE_HOSTLINK_FOCUS_SHIFT_SHIFTED && target == task_id;
}

void slashvibe_hostlink_init(sv_hostlink_app_config_t config)
{
    s_receiver = config.receiver;
    if(s_receiver != NULL && (s_receiver->channel == NULL || s_receiver->publish == NULL)) {
        ESP_LOGE(TAG, "Invalid snapshot receiver");
        s_receiver = NULL;
    }
    s_store = s_receiver != NULL ? s_receiver->store : NULL;
    s_task_navigation = config.task_navigation;
    if(s_receiver != NULL && s_receiver->init != NULL) s_receiver->init();
    if(s_snapshot_transaction_mutex == NULL) {
        s_snapshot_transaction_mutex = xSemaphoreCreateMutexStatic(&s_snapshot_transaction_mutex_storage);
        if(s_snapshot_transaction_mutex == NULL) {
            ESP_LOGE(TAG, "Failed to create HostLink snapshot transaction mutex");
        }
    }
    if(!sv_plugin_store_init()) ESP_LOGE(TAG, "Failed to create the plugin store lock");
    reset_stats();
    slashvibe_hostlink_freshness_init(&s_freshness);
    reset_protocol_session(false);
    if(s_maintenance_task == NULL) {
        s_maintenance_task = xTaskCreateStatic(
            hostlink_maintenance_task,
            "hostlink_maintenance",
            HOSTLINK_MAINTENANCE_TASK_STACK_BYTES,
            NULL,
            3,
            s_maintenance_task_stack,
            &s_maintenance_task_state);
        if(s_maintenance_task == NULL) {
            ESP_LOGE(TAG, "Failed to create HostLink maintenance task");
        }
    }
}

void slashvibe_hostlink_cdc_disconnected(void)
{
    request_cdc_transition(HOSTLINK_PENDING_CDC_DISCONNECTED);
}

void slashvibe_hostlink_cdc_timed_out(void)
{
    request_cdc_transition(HOSTLINK_PENDING_CDC_TIMED_OUT);
}

void slashvibe_hostlink_cdc_set_suspended(bool suspended)
{
    taskENTER_CRITICAL(&s_session_mux);
    s_pending_usb_suspended = suspended;
    s_pending_usb_suspend_seen |= suspended;
    s_pending_usb_power_ms = hostlink_now_ms();
    s_pending_cdc_transitions |= HOSTLINK_PENDING_CDC_POWER_CHANGED;
    taskEXIT_CRITICAL(&s_session_mux);
    if(!take_snapshot_transaction_mutex(HOSTLINK_SNAPSHOT_TRANSACTION_TIMEOUT_MS)) return;
    const uint32_t actions = consume_pending_cdc_transitions_locked();
    const uint32_t applied = apply_pending_freshness_actions_locked(actions);
    (void)xSemaphoreGive(s_snapshot_transaction_mutex);
    finish_freshness_actions(applied);
}

bool slashvibe_hostlink_get_host_display_state(slashvibe_host_display_state_snapshot_t *out)
{
    if(out == NULL) return false;
    taskENTER_CRITICAL(&s_session_mux);
    *out = (slashvibe_host_display_state_snapshot_t){
        .state = SLASHVIBE_HOST_DISPLAY_UNKNOWN,
        .session_generation = s_session_generation,
    };
    const bool known = s_protocol_ready && !s_protocol_reset_pending &&
        (s_pending_cdc_transitions & HOSTLINK_PENDING_CDC_DISCONNECTED) == 0U &&
        s_host_display_state.state != SLASHVIBE_HOST_DISPLAY_UNKNOWN &&
        s_host_display_state.session_id == s_session_id &&
        s_host_display_state.session_generation == s_session_generation;
    if(known) *out = s_host_display_state;
    taskEXIT_CRITICAL(&s_session_mux);
    return known;
}

void slashvibe_hostlink_get_runtime_stats(slashvibe_hostlink_runtime_stats_t *out)
{
    if(out == NULL) return;
    taskENTER_CRITICAL(&s_stats_mux);
    *out = s_stats;
    taskEXIT_CRITICAL(&s_stats_mux);
    /* A blocked snapshot transaction may defer reset cleanup. Read admission's
     * authoritative state so diagnostics do not claim that session is ready. */
    taskENTER_CRITICAL(&s_session_mux);
    out->protocol_ready = s_protocol_ready;
    out->usb_suspended = s_freshness.usb_suspended;
    out->session_generation = s_session_generation;
    taskEXIT_CRITICAL(&s_session_mux);
}

bool slashvibe_hostlink_capture_health(slashvibe_cards_state_t *cards,
                                      slashvibe_hostlink_status_t *status,
                                      slashvibe_hostlink_runtime_stats_t *stats,
                                      uint32_t timeout_ms)
{
    if(status == NULL || stats == NULL) return false;
    const uint32_t started = hostlink_now_ms();
    if(!take_snapshot_transaction_mutex(timeout_ms)) return false;
    const uint32_t waited = hostlink_now_ms() - started;
    const uint32_t remaining = waited < timeout_ms ? timeout_ms - waited : 0U;
    bool captured = true;
    if(s_store != NULL) {
        captured = s_store->capture(cards, remaining, status);
    } else {
        *status = SLASHVIBE_HOSTLINK_DISCONNECTED;
        if(cards != NULL) {
            memset(cards, 0, sizeof(*cards));
            cards->selected_index = 0xFFU;
        }
    }
    if(captured) {
        slashvibe_hostlink_get_runtime_stats(stats);
        stats->projection_ready = *status != SLASHVIBE_HOSTLINK_DISCONNECTED;
        stats->pool_stale = s_store != NULL && s_store->stale();
    }
    (void)xSemaphoreGive(s_snapshot_transaction_mutex);
    return captured;
}

bool slashvibe_hostlink_capture_diagnostics(sv_hostlink_diagnostic_snapshot_t *out,
                                           uint32_t timeout_ms)
{
    if(out == NULL || timeout_ms == UINT32_MAX) return false;
    const uint32_t started = hostlink_now_ms();
    if(!take_snapshot_transaction_mutex(timeout_ms)) return false;
    const uint32_t waited = hostlink_now_ms() - started;
    const uint32_t remaining = waited < timeout_ms ? timeout_ms - waited : 0U;
    sv_hostlink_diagnostic_snapshot_t captured = {
        .tasks.selected_index = 0xFFU,
        .status = SLASHVIBE_HOSTLINK_DISCONNECTED,
    };
    bool valid = s_store == NULL;
    if(s_store != NULL && s_store->capture_summary != NULL) {
        valid = s_store->capture_summary(&captured.tasks, remaining, &captured.status);
    }
    if(valid) {
        slashvibe_hostlink_get_runtime_stats(&captured.stats);
        captured.stats.projection_ready = captured.status != SLASHVIBE_HOSTLINK_DISCONNECTED;
        captured.stats.pool_stale = s_store != NULL && s_store->stale();
        *out = captured;
    }
    (void)xSemaphoreGive(s_snapshot_transaction_mutex);
    return valid;
}

void slashvibe_hostlink_note_ui_pipeline(uint32_t capture_us, uint32_t apply_us)
{
    taskENTER_CRITICAL(&s_stats_mux);
    s_stats.ui_sync_count++;
    s_stats.ui_capture_total_us += capture_us;
    if(capture_us > s_stats.ui_capture_max_us) {
        s_stats.ui_capture_max_us = capture_us;
    }
    s_stats.ui_apply_total_us += apply_us;
    if(apply_us > s_stats.ui_apply_max_us) {
        s_stats.ui_apply_max_us = apply_us;
    }
    taskEXIT_CRITICAL(&s_stats_mux);
}



#ifdef SLASHVIBE_HOST_TEST
#include "sv_hostlink_receiver_test.h"
void slashvibe_hostlink_test_bind_focus_shift_state(
    void *transaction_mutex,
    const sv_task_pool_t *pool,
    slashvibe_card_state_t *selected_card,
    slashvibe_cards_state_t *cards,
    bool protocol_ready)
{
    s_snapshot_transaction_mutex = (SemaphoreHandle_t)transaction_mutex;
    s_receiver = &sv_hostlink_task_receiver;
    s_store = s_receiver->store;
    s_task_navigation = true;
    sv_hostlink_tasks_test_bind(pool, selected_card, cards);
    s_business_baseline_stale = pool != NULL && pool->stale;
    s_snapshot_reassembler_initialized = pool != NULL;
    advance_session_generation_locked();
    slashvibe_hostlink_freshness_init(&s_freshness);
    s_protocol_ready = protocol_ready;
    s_maintenance_task = NULL;
    s_test_maintenance_ready = false;
}

void slashvibe_hostlink_test_unbind_focus_shift_state(void)
{
    s_snapshot_transaction_mutex = NULL;
    sv_hostlink_tasks_test_bind(NULL, NULL, NULL);
    s_receiver = NULL;
    s_store = NULL;
    s_task_navigation = false;
    s_snapshot_reassembler_initialized = false;
    s_session_id = 0U;
    s_protocol_ready = false;
    advance_session_generation_locked();
    s_preserve_projection_on_next_hello = false;
    s_maintenance_task = NULL;
    s_test_maintenance_ready = false;
    slashvibe_hostlink_interaction_action_transport_reset();
}

uint64_t slashvibe_hostlink_test_session_id(void)
{
    taskENTER_CRITICAL(&s_session_mux);
    const uint64_t session_id = s_session_id;
    taskEXIT_CRITICAL(&s_session_mux);
    return session_id;
}



bool slashvibe_hostlink_test_protocol_ready(void)
{
    taskENTER_CRITICAL(&s_session_mux);
    bool ready = s_protocol_ready;
    taskEXIT_CRITICAL(&s_session_mux);
    return ready;
}

void slashvibe_hostlink_test_flush_reports(void)
{
    send_physical_reports();
    retry_pending_navigation();
    send_pending_interaction();
}

uint32_t slashvibe_hostlink_test_run_maintenance(void)
{
    uint32_t actions = run_maintenance_transaction(NULL);
    retry_settings_session_reset();
    return actions;
}

void slashvibe_hostlink_test_set_maintenance_ready(bool ready)
{
    s_test_maintenance_ready = ready;
}

#endif
