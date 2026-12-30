#include "bsp/mic_tx_usb.h"
#include "mic_tx_usb_dock.h"
#include "slashvibe_mic_ota_timeouts.h"

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "sdkconfig.h"

static bsp_mic_tx_usb_platform_t s_platform;
esp_err_t bsp_mic_tx_usb_configure_platform(const bsp_mic_tx_usb_platform_t *platform)
{
    if(platform == NULL || platform->other_maintenance_active == NULL) return ESP_ERR_INVALID_ARG;
    if(s_platform.other_maintenance_active != NULL) {
        return s_platform.other_maintenance_active == platform->other_maintenance_active &&
               s_platform.write_formatted == platform->write_formatted
                   ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_platform = *platform;
    return ESP_OK;
}

#ifdef CONFIG_SLASHVIBE_TX_USB_ALLOW_ANY_PID
#define TX_USB_ALLOW_ANY_PID 1
#else
#define TX_USB_ALLOW_ANY_PID 0
#endif

#ifdef CONFIG_SLASHVIBE_TX_USB_GPIO26_27_CONFIRMED
#define TX_USB_HW_CONFIRMED 1
#else
#define TX_USB_HW_CONFIRMED 0
#endif

#if CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE
#include "bsp/pogo_power.h"
#include "esp_bit_defs.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_intr_alloc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "usb/cdc_acm_host.h"
#include "usb/usb_host.h"
#endif

#if CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE

#define TX_USB_HOST_TASK_STACK 4096u
#define TX_USB_HOST_TASK_PRIORITY 10u
#define TX_USB_CDC_TASK_STACK 4096u
#define TX_USB_CDC_TASK_PRIORITY 11u
#define TX_USB_WORKER_STACK 5120u
#define TX_USB_WORKER_PRIORITY 5u
#define TX_USB_RX_STORAGE_BYTES 512u
#define TX_USB_PING_QUEUE_DEPTH 8u
#define TX_USB_OTA_QUEUE_DEPTH 2u
#define TX_USB_OPEN_TIMEOUT_MS 250u
#define TX_USB_OPEN_RETRY_INITIAL_MS 250u
#define TX_USB_OPEN_RETRY_MAX_MS 2000u
#define TX_USB_WORKER_PERIOD_MS 20u
#define TX_USB_DEVICE_POLL_MS 100u
#define TX_USB_CLOSE_RETRY_INITIAL_MS 20u
#define TX_USB_CLOSE_RETRY_MAX_MS 500u

static const char *TAG = "tx_usb_maint";
static slashvibe_tx_usb_runtime_status_t s_status;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static slashvibe_tx_usb_session_t s_session;
static StaticStreamBuffer_t s_rx_stream_state;
static uint8_t s_rx_stream_storage[TX_USB_RX_STORAGE_BYTES + 1u];
static StreamBufferHandle_t s_rx_stream;
static StaticQueue_t s_ping_queue_state;
static uint8_t s_ping_queue_storage[TX_USB_PING_QUEUE_DEPTH * sizeof(uint32_t)];
static QueueHandle_t s_ping_queue;
typedef struct {
    uint32_t request_id;
    bool tracked;
    uint32_t disconnects;
    uint64_t deadline_us;
    uint16_t length;
    uint8_t payload[SLASHVIBE_AW_UART_OTA_TX_MAX_PAYLOAD];
} tx_usb_ota_request_t;
static StaticQueue_t s_ota_queue_state;
static uint8_t s_ota_queue_storage[TX_USB_OTA_QUEUE_DEPTH *
                                   sizeof(tx_usb_ota_request_t)];
static QueueHandle_t s_ota_queue;
typedef struct {
    uint32_t generation;
    uint8_t payload[8];
} tx_usb_pair_request_t;
static StaticQueue_t s_pair_queue_state;
static uint8_t s_pair_queue_storage[8u * sizeof(tx_usb_pair_request_t)];
static QueueHandle_t s_pair_queue;
static uint32_t s_pair_generation;
static bool s_pair_inflight;
static uint32_t s_ota_pending;
static bool s_ota_active;
static uint16_t s_ota_last_wire_sequence;
static uint32_t s_ota_next_request_id;
static uint32_t s_ota_last_request_id;
static bool s_ota_last_tracked;
static uint64_t s_ota_query_until_us;
static slashvibe_tx_usb_pair_cb_t s_pair_callback;
static void *s_pair_context;
static TaskHandle_t s_host_task;
static TaskHandle_t s_worker_task;
static StaticTask_t s_worker_task_state;
static EXT_RAM_BSS_ATTR StackType_t
    s_worker_task_stack[TX_USB_WORKER_STACK / sizeof(StackType_t)];
static cdc_acm_dev_hdl_t s_cdc;
static atomic_bool s_disconnect_pending;
static atomic_bool s_close_pending;
static atomic_bool s_activated;
static atomic_bool s_stop_requested;
static uint32_t s_power_ready_since_ms;
static slashvibe_tx_usb_dock_tracker_t s_dock;
static bool s_logical_disconnect_applied;
static slashvibe_tx_usb_ota_status_cb_t s_ota_status_callback;
static void *s_ota_status_context;

/* One explicit LOG read at a time, below maintenance and heartbeat traffic. */
static uint64_t s_log_queued_until_us;

/* One request stays live until return. The USB worker copies its ID and retains no stack pointers. */
static uint32_t s_control_next;
static struct {
    uint32_t id;
    uint32_t host_generation;
    uint32_t enumerations;
    uint32_t ping_timeouts;
    int64_t deadline_us;
    bool (*is_current)(uint32_t generation);
    slashvibe_tx_usb_control_frame_t request;
    slashvibe_tx_usb_control_frame_t reply;
    bool issued;
    esp_err_t result;
} s_control;

static bool link_closing(void)
{
    return atomic_load(&s_disconnect_pending) || atomic_load(&s_close_pending);
}

static bool control_session_ready(void)
{
    return s_status.runtime_started && s_session.ac710_compat &&
           s_session.status.enumerated && s_session.status.protocol_ready &&
           !atomic_load(&s_stop_requested);
}

bool bsp_mic_tx_usb_control_connected(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool connected = control_session_ready() && !link_closing();
    portEXIT_CRITICAL(&s_lock);
    return connected;
}

static bool control_same_session(void)
{
    return control_session_ready() && s_session.status.enumerations == s_control.enumerations &&
           s_session.status.ping_timeouts == s_control.ping_timeouts;
}

static bool control_reply_pending(void)
{
    return s_control.id && s_control.issued && s_control.result == ESP_ERR_NOT_FINISHED &&
           control_same_session();
}

/* ID 1 requests PING. Local IDs starting at 3 distinguish stale queue entries.
 * s_lock protects the probe state. Only one synchronous caller may wait at a time. */
static uint32_t s_ping_probe_next = 2;
static struct {
    bsp_mic_tx_usb_ping_receipt_t receipt;
    int64_t deadline_us;
    uint32_t replies_before;
    esp_err_t result;
    bool claimed, finished, sent;
} s_ping_probe;

static bool ping_probe_link_current(void)
{
    return !atomic_load(&s_stop_requested) && !atomic_load(&s_close_pending) &&
        !atomic_load(&s_disconnect_pending) && s_session.status.enumerated &&
        s_session.status.enumerations == s_ping_probe.receipt.generation &&
        s_session.status.disconnects == s_ping_probe.receipt.disconnects;
}

static void ping_probe_finish(esp_err_t result)
{
    s_ping_probe.result = result;
    s_ping_probe.finished = true;
}

static void ping_probe_progress(void)
{
    if(!s_ping_probe.claimed || (s_ping_probe.finished && s_ping_probe.result != ESP_OK)) return;
    if(!ping_probe_link_current()) ping_probe_finish(ESP_ERR_INVALID_STATE);
    else if(!s_ping_probe.finished && esp_timer_get_time() >= s_ping_probe.deadline_us)
        ping_probe_finish(ESP_ERR_TIMEOUT);
    else if(!s_ping_probe.finished && s_ping_probe.sent &&
            (!s_session.status.ping_pending || s_session.pending_inner_sequence != s_ping_probe.receipt.inner_sequence))
        ping_probe_finish(ESP_ERR_TIMEOUT);
}

static bool ping_probe_encode(uint32_t request, uint8_t *wire, size_t *length)
{
    if(!s_ping_probe.claimed || request != s_ping_probe.receipt.request_id) return false;
    ping_probe_progress();
    if(s_ping_probe.finished) return false;
    if(s_session.status.ping_pending) { ping_probe_finish(ESP_ERR_NOT_FINISHED); return false; }
    if(!s_session.status.protocol_ready || !slashvibe_tx_usb_session_request_ping(
        &s_session, (uint64_t)esp_timer_get_time(), wire, length)) {
        ping_probe_finish(ESP_ERR_INVALID_STATE);return false;
    }
    s_ping_probe.receipt.wire_sequence = s_session.tx_wire_sequence;
    s_ping_probe.receipt.inner_sequence = s_session.pending_inner_sequence;
    s_ping_probe.replies_before = s_session.status.ping_replies;
    return true;
}

static uint32_t ping_probe_send_budget(uint32_t request)
{
    ping_probe_progress();
    int64_t remaining = s_ping_probe.deadline_us - esp_timer_get_time();
    uint32_t budget = remaining > 0 ? (uint32_t)(remaining / 1000) : 0;
    if(request != s_ping_probe.receipt.request_id || !s_ping_probe.claimed || s_ping_probe.finished) budget = 0;
    if(budget > CONFIG_SLASHVIBE_TX_USB_PING_TIMEOUT_MS) budget = CONFIG_SLASHVIBE_TX_USB_PING_TIMEOUT_MS;
    if(!budget && request == s_ping_probe.receipt.request_id &&
       s_session.pending_inner_sequence == s_ping_probe.receipt.inner_sequence) {
        slashvibe_tx_usb_session_note_tx_error(&s_session);
        s_status.session = s_session.status;
    }
    return budget;
}

static void ping_probe_sent(uint32_t request, esp_err_t result)
{
    if(!s_ping_probe.claimed || s_ping_probe.finished || request != s_ping_probe.receipt.request_id) return;
    if(result != ESP_OK) ping_probe_finish(result);
    else s_ping_probe.sent = true;
}

static void ping_probe_observe(void)
{
    if(!s_ping_probe.claimed || s_ping_probe.finished || !s_ping_probe.sent) return;
    if(ping_probe_link_current() && esp_timer_get_time() < s_ping_probe.deadline_us &&
       s_session.pending_inner_sequence == s_ping_probe.receipt.inner_sequence &&
       !s_session.status.ping_pending && s_session.status.ping_replies == s_ping_probe.replies_before + 1u) {
        s_ping_probe.receipt.reply_count = s_session.status.ping_replies;
        ping_probe_finish(ESP_OK);
    } else ping_probe_progress();
}

/* Diagnostic history survives prepare retries and consumes no internal heap.
 * Only task-context callers access it; no flash/cache-disabled ISR uses PSRAM. */
static EXT_RAM_BSS_ATTR struct {
    slashvibe_tx_usb_diag_event_t ring[SLASHVIBE_TX_USB_DIAG_EVENTS];
    slashvibe_tx_usb_diag_event_t first_open, first_no_mem;
    slashvibe_tx_usb_diag_summary_t summary;
    slashvibe_tx_usb_diag_descriptor_t descriptor;
    uint8_t device[18];
    uint8_t config[SLASHVIBE_TX_USB_DIAG_CONFIG_BYTES];
    uint32_t host_count;
    esp_err_t last_open_result, last_open_detail, last_host_error;
    uint32_t last_open_stage;
    bool open_observed;
} s_diag;

static slashvibe_tx_usb_diag_event_t diag_event(uint32_t kind,
                                               esp_err_t result,
                                               uint32_t detail)
{
    const slashvibe_tx_usb_diag_event_t event = {
        .at_ms = (uint32_t)(esp_timer_get_time() / 1000),
        .internal_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
        .internal_largest = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
        .kind = kind, .result = result, .detail = detail,
    };
    return event;
}

static void diag_append_locked(slashvibe_tx_usb_diag_event_t *event)
{
    event->sequence = s_diag.summary.next_sequence++;
    s_diag.ring[event->sequence % SLASHVIBE_TX_USB_DIAG_EVENTS] = *event;
    if (s_diag.summary.next_sequence > SLASHVIBE_TX_USB_DIAG_EVENTS) {
        s_diag.summary.first_sequence++;
        s_diag.summary.overwritten++;
    }
}

static void diag_record(uint32_t kind, esp_err_t result, uint32_t detail)
{
    slashvibe_tx_usb_diag_event_t event = diag_event(kind, result, detail);
    portENTER_CRITICAL(&s_lock);
    bool record = true;
    if (kind == SLASHVIBE_TX_USB_DIAG_HOST_ERROR) {
        s_diag.summary.host_errors++;
        record = s_diag.summary.host_errors == 1u || result != s_diag.last_host_error;
        s_diag.last_host_error = result;
    } else if (kind == SLASHVIBE_TX_USB_DIAG_NO_CLIENTS) {
        s_diag.summary.no_clients++;
    }
    if (record) diag_append_locked(&event);
    portEXIT_CRITICAL(&s_lock);
}

static esp_err_t diag_prepare_result(esp_err_t result, uint32_t stage)
{
    diag_record(SLASHVIBE_TX_USB_DIAG_PREPARE, result, stage);
    return result;
}

static void diag_note_open(esp_err_t result)
{
    cdc_acm_host_open_diagnostics_t native = {0};
    (void)cdc_acm_host_get_open_diagnostics(&native);
    slashvibe_tx_usb_diag_event_t event = diag_event(
        SLASHVIBE_TX_USB_DIAG_OPEN, result, (uint32_t)native.result);
    event.attempt = native.attempt;
    event.stage = native.stage;
    event.elapsed_ms = native.elapsed_ms;
    event.device_count = native.device_count;
    event.matched_address = native.matched_address;
    event.config_length = native.config_length;
    portENTER_CRITICAL(&s_lock);
    const bool changed = !s_diag.open_observed || result == ESP_OK ||
        result != s_diag.last_open_result || native.result != s_diag.last_open_detail ||
        native.stage != s_diag.last_open_stage;
    if (changed) diag_append_locked(&event);
    s_diag.open_observed = true;
    s_diag.last_open_result = result;
    s_diag.last_open_detail = native.result;
    s_diag.last_open_stage = native.stage;
    if (result != ESP_OK) {
        s_diag.summary.open_failures++;
        if (!s_diag.summary.first_open_valid) {
            s_diag.first_open = event;
            s_diag.summary.first_open_valid = true;
        }
        unsigned i;
        for (i = 0; i < SLASHVIBE_TX_USB_DIAG_ERROR_TYPES; ++i) {
            slashvibe_tx_usb_diag_error_t *error = &s_diag.summary.errors[i];
            if (error->count == 0u || error->result == result) {
                error->result = result;
                error->count++;
                break;
            }
        }
        if (i == SLASHVIBE_TX_USB_DIAG_ERROR_TYPES) s_diag.summary.other_error_types++;
    }
    /* The CDC finder may return NOT_FOUND after an inner allocation failure.
     * Preserve that first NO_MEM as well as the actual API return value. */
    if (result == ESP_ERR_NO_MEM || native.result == ESP_ERR_NO_MEM) {
        s_diag.summary.open_no_mem++;
        if (!s_diag.summary.first_no_mem_valid) {
            s_diag.first_no_mem = event;
            s_diag.summary.first_no_mem_valid = true;
        }
    }
    portEXIT_CRITICAL(&s_lock);
}

static void diag_host_count(uint32_t count)
{
    portENTER_CRITICAL(&s_lock);
    const bool changed = count != s_diag.host_count ||
        s_status.usb_device_present != (count > 0u);
    portEXIT_CRITICAL(&s_lock);
    if (!changed) return;
    slashvibe_tx_usb_diag_event_t event = diag_event(
        SLASHVIBE_TX_USB_DIAG_HOST_COUNT, ESP_OK, count);
    portENTER_CRITICAL(&s_lock);
    if (count != s_diag.host_count || s_status.usb_device_present != (count > 0u)) {
        event.device_count = count;
        s_diag.host_count = count;
        diag_append_locked(&event);
    }
    s_status.usb_device_present = count > 0u;
    portEXIT_CRITICAL(&s_lock);
}

static const char *usb_speed_name(usb_speed_t speed)
{
    switch (speed) {
    case USB_SPEED_LOW: return "LS";
    case USB_SPEED_FULL: return "FS";
    case USB_SPEED_HIGH: return "HS";
    default: return "UNKNOWN";
    }
}

static void usb_device_seen(usb_device_handle_t usb_dev)
{
    const usb_device_desc_t *device_desc = NULL;
    const usb_config_desc_t *config_desc = NULL;
    usb_device_info_t device_info = {0};
    const esp_err_t info_result = usb_host_device_info(usb_dev, &device_info);
    const esp_err_t device_result =
        usb_host_get_device_descriptor(usb_dev, &device_desc);
    const esp_err_t config_result =
        usb_host_get_active_config_descriptor(usb_dev, &config_desc);

    slashvibe_tx_usb_diag_event_t seen = diag_event(
        SLASHVIBE_TX_USB_DIAG_DEVICE_SEEN, info_result,
        device_result == ESP_OK && device_desc != NULL ?
            ((uint32_t)device_desc->idVendor << 16) | device_desc->idProduct : 0u);
    seen.matched_address = info_result == ESP_OK ? device_info.dev_addr : 0u;
    seen.config_length = config_result == ESP_OK && config_desc != NULL ?
        config_desc->wTotalLength : 0u;

    portENTER_CRITICAL(&s_lock);
    diag_append_locked(&seen);
    s_diag.descriptor.generation++;
    s_diag.descriptor.at_ms = seen.at_ms;
    s_diag.descriptor.address = seen.matched_address;
    s_diag.descriptor.device_result = device_result;
    s_diag.descriptor.config_result = config_result;
    s_diag.descriptor.device_length = device_result == ESP_OK && device_desc != NULL ?
        sizeof(s_diag.device) : 0u;
    s_diag.descriptor.device_stored = s_diag.descriptor.device_length;
    s_diag.descriptor.config_length = seen.config_length;
    s_diag.descriptor.config_stored = seen.config_length < sizeof(s_diag.config) ?
        seen.config_length : sizeof(s_diag.config);
    if (s_diag.descriptor.device_stored != 0u)
        memcpy(s_diag.device, device_desc, s_diag.descriptor.device_stored);
    if (s_diag.descriptor.config_stored != 0u)
        memcpy(s_diag.config, config_desc, s_diag.descriptor.config_stored);
    s_status.usb_device_present = true;
    s_status.usb_device_ever_seen = true;
    s_status.usb_enumerations++;
    if (info_result == ESP_OK) {
        s_status.usb_device_address = device_info.dev_addr;
        s_status.usb_device_speed = (uint8_t)device_info.speed;
    } else {
        s_status.usb_descriptor_errors++;
    }
    if (device_result == ESP_OK && device_desc != NULL) {
        s_status.usb_device_vid = device_desc->idVendor;
        s_status.usb_device_pid = device_desc->idProduct;
        s_status.usb_device_class = device_desc->bDeviceClass;
        s_status.usb_device_subclass = device_desc->bDeviceSubClass;
        s_status.usb_device_protocol = device_desc->bDeviceProtocol;
    } else {
        s_status.usb_descriptor_errors++;
    }
    if (config_result == ESP_OK && config_desc != NULL) {
        s_status.usb_device_interfaces = config_desc->bNumInterfaces;
    } else {
        s_status.usb_descriptor_errors++;
    }
    portEXIT_CRITICAL(&s_lock);

    if (device_result == ESP_OK && device_desc != NULL) {
        ESP_LOGI(TAG,
                 "USB link enumerated addr=%u speed=%s vid=%04x pid=%04x class=%02x interfaces=%u",
                 info_result == ESP_OK ? device_info.dev_addr : 0u,
                 info_result == ESP_OK ? usb_speed_name(device_info.speed) : "UNKNOWN",
                 device_desc->idVendor, device_desc->idProduct,
                 device_desc->bDeviceClass,
                 config_result == ESP_OK && config_desc != NULL ?
                     config_desc->bNumInterfaces : 0u);
    } else {
        ESP_LOGW(TAG, "USB device enumerated but descriptor probe failed");
    }
}

static bool pogo_is_ready(board_pogo_power_status_t *power)
{
    board_pogo_power_get_status(power);
    return power->supported && power->initialized && power->output_enabled &&
           !power->fault_active && !power->fault_latched;
}

static void host_event_task(void *context)
{
    (void)context;
    for (;;) {
        uint32_t flags = 0u;
        const esp_err_t result =
            usb_host_lib_handle_events(pdMS_TO_TICKS(100), &flags);
        cdc_acm_host_notify_lib_events_processed();
        if (result != ESP_OK && result != ESP_ERR_TIMEOUT) {
            diag_record(SLASHVIBE_TX_USB_DIAG_HOST_ERROR, result, flags);
            ESP_LOGW(TAG, "host event error: %s", esp_err_to_name(result));
        }
        if ((flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) != 0u) {
            const esp_err_t free_result = usb_host_device_free_all();
            diag_record(SLASHVIBE_TX_USB_DIAG_NO_CLIENTS, free_result, flags);
        }
        if ((flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) != 0u) {
            diag_record(SLASHVIBE_TX_USB_DIAG_ALL_FREE, ESP_OK, flags);
        }
    }
}

static bool cdc_rx(const uint8_t *data, size_t length, void *context)
{
    (void)context;
    if (s_rx_stream == NULL) return false;
    /* Never append bytes received after disconnect to the previous connection's last frame. */
    const size_t accepted = link_closing() ? 0u : xStreamBufferSend(s_rx_stream, data, length, 0u);
    if (accepted != length) {
        portENTER_CRITICAL(&s_lock);
        s_status.rx_queue_drops += (uint32_t)(length - accepted);
        portEXIT_CRITICAL(&s_lock);
    }
    if (s_worker_task != NULL) xTaskNotifyGive(s_worker_task);
    return true;
}

static void cdc_event(const cdc_acm_host_dev_event_data_t *event,
                      void *context)
{
    (void)context;
    if (event == NULL) return;
    if (event->type == CDC_ACM_HOST_ERROR) {
        diag_record(SLASHVIBE_TX_USB_DIAG_CDC_ERROR, event->data.error, 0u);
        /* Upstream stops polling BULK IN after a transfer error. Reuse the
         * serialized close/reopen path instead of retaining a dead handle. */
        portENTER_CRITICAL(&s_lock);
        s_status.cdc_transfer_errors++;
        portEXIT_CRITICAL(&s_lock);
        atomic_store(&s_disconnect_pending, true);
        if (s_worker_task != NULL) xTaskNotifyGive(s_worker_task);
    } else if (event->type == CDC_ACM_HOST_DEVICE_DISCONNECTED) {
        diag_record(SLASHVIBE_TX_USB_DIAG_CDC_DISCONNECT, ESP_OK, 0u);
        atomic_store(&s_disconnect_pending, true);
        if (s_worker_task != NULL) xTaskNotifyGive(s_worker_task);
    } else if (event->type == CDC_ACM_HOST_TRANSFER_SUBMIT_ERROR) {
        /* A rejected IN submission has no completion callback. Let the
         * existing worker serialize close/reopen; do not close or retry here. */
        atomic_store(&s_disconnect_pending, true);
        if (s_worker_task != NULL) xTaskNotifyGive(s_worker_task);
    }
}

static void request_close(void)
{
    /* Persistent power loss or shutdown must not make the worker wake itself on every pass. */
    if (!atomic_exchange(&s_close_pending, true) && s_worker_task != NULL) {
        xTaskNotifyGive(s_worker_task);
    }
}

/* Save matched replies under the worker lock before a TX reset can clear the session.
 * The waiting task checks the host generation again before taking the reply. */
static void feed_session_locked(const uint8_t *rx, size_t received)
{
    const int64_t now = esp_timer_get_time();
    slashvibe_tx_usb_session_feed(&s_session, rx, received, (uint64_t)now);
    if (s_session.control.reply.sequence && control_reply_pending() && now < s_control.deadline_us) {
        s_control.reply = s_session.control.reply;
        s_control.result = ESP_OK;
    }
}

/* CDC may report a reply and then a disconnect before the worker wakes.
 * Drain only queued bytes, without waiting, sending or invoking other maintenance callbacks. */
static void finish_control_rx(void)
{
    uint8_t rx[64];
    for (size_t left = TX_USB_RX_STORAGE_BYTES; left > 0;) {
        portENTER_CRITICAL(&s_lock);
        const bool pending = control_reply_pending();
        portEXIT_CRITICAL(&s_lock);
        if (!pending) {
            break;
        }
        const size_t capacity = left < sizeof(rx) ? left : sizeof(rx);
        const size_t received = xStreamBufferReceive(s_rx_stream, rx, capacity, 0);
        if (!received) {
            break;
        }
        portENTER_CRITICAL(&s_lock);
        feed_session_locked(rx, received);
        portEXIT_CRITICAL(&s_lock);
        left -= received;
    }
}

static esp_err_t service_close(void)
{
    cdc_acm_dev_hdl_t device;
    finish_control_rx();
    portENTER_CRITICAL(&s_lock);
    device = s_cdc;
    s_status.close_pending = device != NULL;
    if (device != NULL && !s_logical_disconnect_applied) {
        s_status.dtr_rts_asserted = false;
        slashvibe_tx_usb_session_on_disconnected(&s_session);
        s_log_queued_until_us = 0;
        s_ota_active = false;
        s_ota_last_request_id = 0u;
        s_ota_query_until_us = 0u;
        /* Invalidate queued pair writes across a USB reconnect. The coordinator
         * observes the disconnect and requires an explicit new transaction. */
        s_pair_generation++;
        s_status.session = s_session.status;
        s_logical_disconnect_applied = true;
    }
    portEXIT_CRITICAL(&s_lock);
    if (device == NULL) {
        atomic_store(&s_close_pending, false);
        portENTER_CRITICAL(&s_lock);
        s_status.close_pending = false;
        s_logical_disconnect_applied = false;
        portEXIT_CRITICAL(&s_lock);
        return ESP_OK;
    }

    portENTER_CRITICAL(&s_lock);
    s_status.close_attempts++;
    portEXIT_CRITICAL(&s_lock);
    const esp_err_t result = cdc_acm_host_close(device);
    portENTER_CRITICAL(&s_lock);
    if (result == ESP_OK) {
        if (s_cdc == device) s_cdc = NULL;
        s_status.close_pending = false;
        s_logical_disconnect_applied = false;
    } else if (result == ESP_ERR_NOT_FINISHED) {
        s_status.close_retries++;
    } else {
        s_status.close_errors++;
    }
    portEXIT_CRITICAL(&s_lock);
    if (result == ESP_OK) {
        atomic_store(&s_close_pending, false);
        if (s_rx_stream != NULL) (void)xStreamBufferReset(s_rx_stream);
    }
    return result;
}

static bool try_open(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool can_open = s_cdc == NULL && s_session.status.power_ready &&
                          !atomic_load(&s_stop_requested);
    if (can_open) s_status.open_attempts++;
    portEXIT_CRITICAL(&s_lock);
    if (!can_open) return false;

    const cdc_acm_host_device_config_t config = {
        .connection_timeout_ms = TX_USB_OPEN_TIMEOUT_MS,
        /* One protocol record per host transfer. USB still uses 64-byte
         * packets; avoid four separate blocking submissions for one DATA. */
        .out_buffer_size = SLASHVIBE_AW_UART_TX_MAX_WIRE,
        .in_buffer_size = 64u,
        .event_cb = cdc_event,
        .data_cb = cdc_rx,
        .user_arg = NULL,
    };
    cdc_acm_dev_hdl_t opened = NULL;
    const uint16_t pid = TX_USB_ALLOW_ANY_PID ?
                         CDC_HOST_ANY_PID : CONFIG_SLASHVIBE_TX_USB_PID;
    esp_err_t result = cdc_acm_host_open(CONFIG_SLASHVIBE_TX_USB_VID, pid,
                                         CONFIG_SLASHVIBE_TX_USB_CDC_INTERFACE,
                                         &config, &opened);
    const esp_err_t open_result = result;
    diag_note_open(open_result);
    if (result == ESP_OK && opened != NULL) {
        result = cdc_acm_host_set_control_line_state(opened, true, true);
        diag_record(SLASHVIBE_TX_USB_DIAG_DTR, result, 0u);
    }
    bool close_opened = false;
    portENTER_CRITICAL(&s_lock);
    if (result == ESP_OK && opened != NULL && s_session.status.power_ready &&
        !atomic_load(&s_stop_requested)) {
        s_cdc = opened;
        s_status.dtr_rts_asserted = true;
        (void)slashvibe_tx_usb_session_on_enumerated(&s_session);
    } else {
        if (open_result != ESP_OK) {
            s_status.last_cdc_open_error = open_result;
        } else if (opened != NULL && result != ESP_OK) {
            s_status.dtr_rts_errors++;
            s_status.last_control_line_error = result;
        }
        s_status.open_errors++;
        if (opened != NULL) {
            /* Publish ownership before closing so a retryable close can retain
             * the handle instead of leaking it. This also covers power/stop
             * state changing while the blocking open call was in progress. */
            s_cdc = opened;
            close_opened = true;
        }
    }
    s_status.session = s_session.status;
    const bool keep = !close_opened && s_cdc == opened && opened != NULL;
    portEXIT_CRITICAL(&s_lock);
    if (close_opened) request_close();
    return keep;
}

static void note_send_failure(const tx_usb_ota_request_t *request,
                             uint16_t sequence, uint8_t stage, esp_err_t result,
                             size_t length, uint32_t budget_ms, uint32_t elapsed_us)
{
    slashvibe_tx_usb_send_failure_t failure = {
        .valid = true, .stage = stage, .result = result,
        .at_ms = (uint32_t)(esp_timer_get_time() / 1000),
        .elapsed_us = elapsed_us, .budget_ms = budget_ms,
        .wire_sequence = sequence, .wire_length = (uint32_t)length,
    };
    if (request != NULL) {
        failure.request_id = request->tracked ? request->request_id : 0u;
        failure.op = request->payload[0];
        if (failure.op == SLASHVIBE_TX_USB_OTA_OP_DATA && request->length >= 5u) {
            for (unsigned i = 0; i < 4; ++i)
                failure.offset |= (uint32_t)request->payload[i + 1u] << (8u * i);
        }
    }
    portENTER_CRITICAL(&s_lock);
    if (!s_status.first_send_failure.valid) s_status.first_send_failure = failure;
    s_status.last_send_failure = failure;
    if (failure.request_id != 0u) s_status.last_ota_send_failure = failure;
    portEXIT_CRITICAL(&s_lock);
}

static esp_err_t send_wire(const uint8_t *wire, size_t length, uint32_t timeout_ms)
{
    portENTER_CRITICAL(&s_lock);
    cdc_acm_dev_hdl_t device = s_cdc;
    portEXIT_CRITICAL(&s_lock);
    const esp_err_t result = device == NULL ? ESP_ERR_INVALID_STATE :
        cdc_acm_host_data_tx_blocking(device, wire, length, timeout_ms);
    if (result != ESP_OK) {
        portENTER_CRITICAL(&s_lock);
        slashvibe_tx_usb_session_note_tx_error(&s_session);
        s_status.session = s_session.status;
        portEXIT_CRITICAL(&s_lock);
        /* A timeout may have partially submitted the record. Do not keep
         * sending PING/QUERY into this failed pipe. The worker closes/reopens
         * it, then the existing OTA sender reconciles the accepted offset.
         * No VBUS toggle and no automatic replay (especially END). */
        request_close();
    }
    return result;
}

/* The worker owns timers and transmit buffers. Opening and closing have independent backoff. */
typedef struct {
    uint32_t due_ms;
    uint32_t delay_ms;
} retry_timer_t;

typedef struct {
    retry_timer_t open;
    retry_timer_t close;
    uint32_t next_device_poll_ms;
    bool power_was_ready;
} connection_timers_t;

static void defer_retry(retry_timer_t *timer, uint32_t now_ms, uint32_t maximum_ms)
{
    timer->due_ms = now_ms + timer->delay_ms;
    const uint32_t doubled = timer->delay_ms * 2u;
    timer->delay_ms = doubled < maximum_ms ? doubled : maximum_ms;
}

static bool update_connection_state(connection_timers_t *timers, bool power_healthy,
                                    const board_pogo_power_status_t *power, uint32_t now_ms)
{
    if ((int32_t)(now_ms - timers->next_device_poll_ms) >= 0) {
        usb_host_lib_info_t host_info = {0};
        if (usb_host_lib_info(&host_info) == ESP_OK) {
            diag_host_count(host_info.num_devices);
        }
        timers->next_device_poll_ms = now_ms + TX_USB_DEVICE_POLL_MS;
    }

    if (!power_healthy) {
        s_power_ready_since_ms = 0u;
    } else if (s_power_ready_since_ms == 0u) {
        s_power_ready_since_ms = now_ms;
    }
    const bool ready = power_healthy &&
        now_ms - s_power_ready_since_ms >= CONFIG_SLASHVIBE_TX_USB_VBUS_STABLE_MS;
    if (!ready || !timers->power_was_ready) {
        /* Try opening as soon as VBUS stabilizes. */
        timers->open = (retry_timer_t){now_ms, TX_USB_OPEN_RETRY_INITIAL_MS};
    }
    if (!ready && timers->power_was_ready) {
        /* Fence new bytes and drain a queued reply before set_power clears the handshake. */
        portENTER_CRITICAL(&s_lock);
        const bool pending = control_reply_pending();
        portEXIT_CRITICAL(&s_lock);
        if (pending) {
            request_close();
            finish_control_rx();
        }
    }
    timers->power_was_ready = ready;
    portENTER_CRITICAL(&s_lock);
    slashvibe_tx_usb_session_set_power(&s_session, ready,
        power->fault_active || power->fault_latched);
    s_status.session = s_session.status;
    const bool has_device = s_cdc != NULL;
    (void)slashvibe_tx_usb_dock_update(&s_dock, ready, s_status.usb_device_present, now_ms);
    portEXIT_CRITICAL(&s_lock);
    const bool disconnected = atomic_load(&s_disconnect_pending);
    if (disconnected) {
        request_close();
        atomic_store(&s_disconnect_pending, false);
        timers->open.delay_ms = TX_USB_OPEN_RETRY_INITIAL_MS;
        timers->open.due_ms = now_ms + timers->open.delay_ms;
    } else if (has_device && (!ready || atomic_load(&s_stop_requested))) {
        request_close();
    }
    return ready;
}

static void retry_close(retry_timer_t *timer, uint32_t now_ms)
{
    /* Zero delay marks the first try. A valid due_ms may wrap to zero. */
    if (!timer->delay_ms) {
        timer->delay_ms = TX_USB_CLOSE_RETRY_INITIAL_MS;
    } else if ((int32_t)(now_ms - timer->due_ms) < 0) {
        return;
    }
    if (service_close() == ESP_OK) {
        *timer = (retry_timer_t){0};
    } else {
        const uint32_t failed_ms = (uint32_t)(esp_timer_get_time() / 1000);
        defer_retry(timer, failed_ms, TX_USB_CLOSE_RETRY_MAX_MS);
    }
}

static bool service_connection(connection_timers_t *timers)
{
    board_pogo_power_status_t power;
    const bool power_healthy = pogo_is_ready(&power);
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    const bool ready = update_connection_state(timers, power_healthy, &power, now_ms);
    if (atomic_load(&s_close_pending)) {
        retry_close(&timers->close, now_ms);
        return false;
    }
    if (atomic_load(&s_stop_requested) || !atomic_load(&s_activated)) {
        return false;
    }
    portENTER_CRITICAL(&s_lock);
    const bool needs_open = s_cdc == NULL;
    portEXIT_CRITICAL(&s_lock);
    if (ready && needs_open && (int32_t)(now_ms - timers->open.due_ms) >= 0) {
        if (try_open()) {
            timers->open = (retry_timer_t){now_ms, TX_USB_OPEN_RETRY_INITIAL_MS};
        } else {
            defer_retry(&timers->open, now_ms, TX_USB_OPEN_RETRY_MAX_MS);
        }
    }
    return true;
}

static void feed_received(const uint8_t *rx, size_t received)
{
    slashvibe_tx_usb_ota_status_t ota_status = {0};
    slashvibe_tx_usb_ota_status_cb_t ota_callback = NULL;
    void *ota_context = NULL;
    uint32_t ota_request_id = 0u;
    portENTER_CRITICAL(&s_lock);
    const uint32_t ota_generation = s_session.status.ota.generation;
    feed_session_locked(rx, received);
    s_status.session = s_session.status;
    ping_probe_observe();
    if (s_session.status.ota.generation != ota_generation) {
        ota_status = s_session.status.ota;
        ota_callback = s_ota_status_callback;
        ota_context = s_ota_status_context;
        ota_request_id = s_ota_last_tracked ? s_ota_last_request_id : 0u;
        s_ota_query_until_us = 0u;
        /* Only a reply to the latest transmitted request proving the
         * TX application is idle may release OTA ownership. An old
         * status or an error during DATA is not proof of OTA exit. */
        if (ota_status.sequence == s_ota_last_wire_sequence &&
            ota_status.state == SLASHVIBE_TX_USB_OTA_STATE_RUNNING) {
            s_ota_active = false;
        }
    }
    portEXIT_CRITICAL(&s_lock);
    if (ota_callback != NULL) {
        ota_callback(&ota_status, ota_request_id, ota_context);
    }
}

static void drain_received(void)
{
    uint8_t rx[64];
    size_t received;
    while ((received = xStreamBufferReceive(s_rx_stream, rx, sizeof(rx), 0u)) > 0u) {
        feed_received(rx, received);
        for (unsigned i = 0u; i < 8u; ++i) {
            uint8_t log[13];
            portENTER_CRITICAL(&s_lock);
            const bool have_log = slashvibe_tx_usb_session_take_log(&s_session, log);
            const uint32_t drops = s_session.status.log_queue_drops;
            portEXIT_CRITICAL(&s_lock);
            if (!have_log) {
                break;
            }
            /* Log outside the lock. Hex encoding keeps device text out of the host command stream. */
            if (s_platform.write_formatted != NULL) {
                s_platform.write_formatted(
                    "SVDBG:TXLOG count=%u flags=%u dropped=%u queue_drops=%lu "
                    "hex=%02x%02x%02x%02x%02x%02x%02x%02x",
                    log[1], log[2], (unsigned)(log[3] | (log[4] << 8)),
                    (unsigned long)drops, log[5], log[6], log[7], log[8],
                    log[9], log[10], log[11], log[12]);
            }
        }
        /* A single USB read can contain several pairing messages. Deliver each outside the lock. */
        for (unsigned i = 0u; i < 8u; ++i) {
            uint8_t pair[8];
            portENTER_CRITICAL(&s_lock);
            const bool have_pair = slashvibe_tx_usb_session_take_pair(&s_session, pair);
            slashvibe_tx_usb_pair_cb_t callback = s_status.pair_active ? s_pair_callback : NULL;
            void *pair_context = s_pair_context;
            portEXIT_CRITICAL(&s_lock);
            if (!have_pair) {
                break;
            }
            if (callback == NULL || !callback(pair, pair_context)) {
                portENTER_CRITICAL(&s_lock);
                s_status.pair_queue_drops++;
                portEXIT_CRITICAL(&s_lock);
            }
        }
    }
}

/* Send at most one frame per pass. Only a nonzero ota_sequence identifies an OTA failure. */
typedef struct {
    tx_usb_ota_request_t ota;
    uint8_t wire[SLASHVIBE_AW_UART_TX_MAX_WIRE];
    size_t length;
    uint16_t ota_sequence;
    uint32_t probe;
    uint32_t control;
    uint32_t host_generation;
    bool (*is_current)(uint32_t generation);
    bool pair;
    bool shipping;
} tx_usb_send_t;

static bool encode_queued_ota(tx_usb_send_t *tx)
{
    uint8_t decoded[SLASHVIBE_AW_UART_TX_MAX_DECODED];
    portENTER_CRITICAL(&s_lock);
    const bool send = tx->ota.disconnects == s_session.status.disconnects &&
        (uint64_t)esp_timer_get_time() < tx->ota.deadline_us &&
        slashvibe_tx_usb_session_encode_ota(
            &s_session, tx->ota.payload, tx->ota.length, decoded,
            tx->wire, &tx->length, &tx->ota_sequence);
    if (s_ota_pending != 0u) {
        s_ota_pending--;
    }
    if (send) {
        if (tx->ota.payload[0] != SLASHVIBE_TX_USB_OTA_OP_QUERY) {
            s_ota_active = true;
        } else {
            s_ota_query_until_us = tx->ota.deadline_us;
        }
        s_ota_last_wire_sequence = tx->ota_sequence;
        s_ota_last_request_id = tx->ota.request_id;
        s_ota_last_tracked = tx->ota.tracked;
    }
    s_status.session = s_session.status;
    portEXIT_CRITICAL(&s_lock);
    if (!send) {
        const bool expired = (uint64_t)esp_timer_get_time() >= tx->ota.deadline_us;
        note_send_failure(&tx->ota, 0u, 1u,
            expired ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_STATE, 0u,
            SV_MIC_OTA_QUEUE_TIMEOUT_MS,
            (uint32_t)((uint64_t)esp_timer_get_time() -
                (tx->ota.deadline_us -
                 (uint64_t)SV_MIC_OTA_QUEUE_TIMEOUT_MS * 1000u)));
    }
    return send;
}

static bool encode_queued(tx_usb_send_t *tx)
{
    if (xQueueReceive(s_ota_queue, &tx->ota, 0u) == pdTRUE) {
        return encode_queued_ota(tx);
    }
    bool send = false;
    uint32_t request;
    tx_usb_pair_request_t pair_request;
    if (xQueueReceive(s_pair_queue, &pair_request, 0u) == pdTRUE) {
        portENTER_CRITICAL(&s_lock);
        if (s_status.pair_active && pair_request.generation == s_pair_generation) {
            send = slashvibe_tx_usb_session_encode_pair(&s_session,
                pair_request.payload, tx->wire, &tx->length);
            s_pair_inflight = tx->pair = send;
            if (!send) {
                s_status.pair_tx_errors++;
            }
        }
        portEXIT_CRITICAL(&s_lock);
    } else if (xQueueReceive(s_ping_queue, &request, 0u) == pdTRUE) {
        portENTER_CRITICAL(&s_lock);
        if (request >= 3u) {
            send = ping_probe_encode(request, tx->wire, &tx->length);
            if (send) {
                tx->probe = request;
            }
        } else {
            send = slashvibe_tx_usb_session_request_ping(
                &s_session, (uint64_t)esp_timer_get_time(), tx->wire, &tx->length);
        }
        s_status.session = s_session.status;
        portEXIT_CRITICAL(&s_lock);
    }
    return send;
}

static bool prepare_send(tx_usb_send_t *tx)
{
    tx->length = 0;
    tx->ota_sequence = 0;
    tx->probe = 0;
    tx->control = 0;
    tx->pair = false;
    tx->shipping = false;
    bool send = encode_queued(tx);
    portENTER_CRITICAL(&s_lock);
    const uint32_t timeouts_before = s_session.status.ping_timeouts;
    portEXIT_CRITICAL(&s_lock);
    if (!send) {
        portENTER_CRITICAL(&s_lock);
        send = slashvibe_tx_usb_session_tick(
            &s_session, (uint64_t)esp_timer_get_time(),
            CONFIG_SLASHVIBE_TX_USB_PING_TIMEOUT_MS,
            CONFIG_SLASHVIBE_TX_USB_HEARTBEAT_MS, tx->wire, &tx->length);
        s_status.session = s_session.status;
        portEXIT_CRITICAL(&s_lock);
    }
    /* Heartbeats above retain priority. This single slot is sent only by
     * the existing worker; never replay it after USB close or timeout. */
    if (!send) {
        portENTER_CRITICAL(&s_lock);
        tx->shipping = send = slashvibe_tx_usb_session_encode_shipping(
            &s_session, (uint64_t)esp_timer_get_time(), tx->wire, sizeof(tx->wire), &tx->length);
        portEXIT_CRITICAL(&s_lock);
    }
    portENTER_CRITICAL(&s_lock);
    const bool heartbeat_timed_out =
        s_session.status.ping_timeouts != timeouts_before;
    if (!send && s_control.id && !s_control.issued &&
        s_control.result == ESP_ERR_NOT_FINISHED && control_same_session() && !link_closing() &&
        !s_session.status.ping_pending) {
        tx->control = s_control.id;
        tx->host_generation = s_control.host_generation;
        tx->is_current = s_control.is_current;
        send = true;
    }
    if (!send && s_log_queued_until_us) {
        const uint64_t now = esp_timer_get_time();
        if (now < s_log_queued_until_us && !s_status.pair_active && !s_ota_active &&
            !s_ota_pending && now >= s_ota_query_until_us) {
            send = slashvibe_tx_usb_session_request_log(
                &s_session, now, tx->wire, sizeof(tx->wire), &tx->length);
        }
        s_log_queued_until_us = 0;
    }
    portEXIT_CRITICAL(&s_lock);
    /* A heartbeat timeout restarts the handshake on the existing CDC connection. */
    return send && !heartbeat_timed_out;
}

static uint32_t encode_control_for_send(tx_usb_send_t *tx)
{
    /* Call the host outside the BSP lock. The request may expire or be replaced meanwhile. */
    const bool current = tx->is_current(tx->host_generation);
    portENTER_CRITICAL(&s_lock);
    if (tx->control != s_control.id) {
        portEXIT_CRITICAL(&s_lock);
        return 0;
    }
    uint32_t budget_ms = 0;
    const int64_t remaining_ms = (s_control.deadline_us - esp_timer_get_time()) / 1000;
    if (!current || !control_same_session() || link_closing()) {
        s_control.result = ESP_ERR_INVALID_STATE;
    } else if (remaining_ms <= 0) {
        s_control.result = ESP_ERR_TIMEOUT;
    } else if (!slashvibe_tx_usb_session_encode_control(&s_session, &s_control.request,
                   tx->wire, sizeof(tx->wire), &tx->length)) {
        s_control.result = ESP_ERR_INVALID_ARG;
    } else {
        s_control.issued = true;
        budget_ms = remaining_ms < CONFIG_SLASHVIBE_TX_USB_PING_TIMEOUT_MS
            ? (uint32_t)remaining_ms : CONFIG_SLASHVIBE_TX_USB_PING_TIMEOUT_MS;
    }
    portEXIT_CRITICAL(&s_lock);
    return budget_ms;
}

static void transmit_prepared(tx_usb_send_t *tx)
{
    uint32_t budget_ms = tx->ota_sequence != 0u ?
        SV_MIC_OTA_WRITE_TIMEOUT_MS : CONFIG_SLASHVIBE_TX_USB_PING_TIMEOUT_MS;
    if (tx->control) {
        budget_ms = encode_control_for_send(tx);
        if (!budget_ms) {
            return;
        }
    } else if (tx->probe) {
        portENTER_CRITICAL(&s_lock);
        budget_ms = ping_probe_send_budget(tx->probe);
        portEXIT_CRITICAL(&s_lock);
    }
    const int64_t started_us = esp_timer_get_time();
    const esp_err_t result = budget_ms ? send_wire(tx->wire, tx->length, budget_ms)
                                       : ESP_ERR_TIMEOUT;
    if (tx->probe) {
        portENTER_CRITICAL(&s_lock);
        ping_probe_sent(tx->probe, result);
        portEXIT_CRITICAL(&s_lock);
    }
    if (result == ESP_OK) {
        return;
    }
    if (tx->control) {
        portENTER_CRITICAL(&s_lock);
        if (tx->control == s_control.id) {
            s_control.result = result;
        }
        portEXIT_CRITICAL(&s_lock);
    } else if (tx->shipping) {
        portENTER_CRITICAL(&s_lock);
        slashvibe_tx_usb_session_shipping_send_failed(&s_session);
        portEXIT_CRITICAL(&s_lock);
    }
    note_send_failure(tx->ota_sequence != 0u ? &tx->ota : NULL,
        tx->ota_sequence, 2u, result, tx->length, budget_ms,
        (uint32_t)(esp_timer_get_time() - started_us));
    if (tx->pair) {
        portENTER_CRITICAL(&s_lock);
        s_status.pair_tx_errors++;
        portEXIT_CRITICAL(&s_lock);
    }
}

static void tx_usb_worker(void *context)
{
    (void)context;
    connection_timers_t timers = {
        .open.delay_ms = TX_USB_OPEN_RETRY_INITIAL_MS,
    };
    tx_usb_send_t tx;
    for (;;) {
        portENTER_CRITICAL(&s_lock);
        slashvibe_tx_usb_session_shipping_tick(&s_session, (uint64_t)esp_timer_get_time());
        portEXIT_CRITICAL(&s_lock);
        if (service_connection(&timers)) {
            drain_received();
            if (prepare_send(&tx)) {
                transmit_prepared(&tx);
            }
            if (tx.pair) {
                portENTER_CRITICAL(&s_lock);
                s_pair_inflight = false;
                portEXIT_CRITICAL(&s_lock);
            }
        }
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(TX_USB_WORKER_PERIOD_MS));
    }
}

esp_err_t slashvibe_tx_usb_runtime_prepare(void)
{
    portENTER_CRITICAL(&s_lock);
    if (s_status.runtime_started) {
        const bool stopped = atomic_load(&s_stop_requested);
        portEXIT_CRITICAL(&s_lock);
        return stopped ? ESP_ERR_INVALID_STATE : ESP_OK;
    }
    memset(&s_status, 0, sizeof(s_status));
    s_status.usb_device_speed = UINT8_MAX;
    s_status.feature_enabled = true;
    s_status.hardware_confirmed = TX_USB_HW_CONFIRMED;
    s_status.configured_vid = CONFIG_SLASHVIBE_TX_USB_VID;
    s_status.configured_pid = CONFIG_SLASHVIBE_TX_USB_PID;
    s_status.pid_wildcard = TX_USB_ALLOW_ANY_PID;
    slashvibe_tx_usb_session_init(&s_session, true);
#if CONFIG_SLASHVIBE_TX_USB_AC710_COMPAT
    slashvibe_tx_usb_session_set_ac710(&s_session, true);
#endif
    portEXIT_CRITICAL(&s_lock);
    if (!TX_USB_HW_CONFIRMED) return diag_prepare_result(ESP_ERR_INVALID_STATE, 1u);
    atomic_store(&s_stop_requested, false);
    atomic_store(&s_disconnect_pending, false);
    atomic_store(&s_close_pending, false);
    atomic_store(&s_activated, false);

    board_pogo_power_status_t power;
    board_pogo_power_get_status(&power);
    /* Reserve the worker even during a recoverable POGO cooldown. It keeps
     * sessions closed until pogo_is_ready() and the VBUS settle gate pass. */
    if (!power.supported || !power.initialized) {
        portENTER_CRITICAL(&s_lock);
        slashvibe_tx_usb_session_set_power(&s_session, false,
            power.fault_active || power.fault_latched);
        s_status.session = s_session.status;
        s_status.start_errors++;
        portEXIT_CRITICAL(&s_lock);
        return diag_prepare_result(ESP_ERR_INVALID_STATE, 2u);
    }
    s_rx_stream = xStreamBufferCreateStatic(TX_USB_RX_STORAGE_BYTES, 1u,
                                             s_rx_stream_storage,
                                             &s_rx_stream_state);
    s_ping_queue = xQueueCreateStatic(TX_USB_PING_QUEUE_DEPTH, sizeof(uint32_t),
                                      s_ping_queue_storage, &s_ping_queue_state);
    s_ota_queue = xQueueCreateStatic(TX_USB_OTA_QUEUE_DEPTH,
                                     sizeof(tx_usb_ota_request_t),
                                     s_ota_queue_storage, &s_ota_queue_state);
    s_pair_queue = xQueueCreateStatic(8u, sizeof(tx_usb_pair_request_t),
                                     s_pair_queue_storage, &s_pair_queue_state);
    if (s_rx_stream == NULL || s_ping_queue == NULL || s_ota_queue == NULL ||
        s_pair_queue == NULL) {
        return diag_prepare_result(ESP_ERR_NO_MEM, 3u);
    }

    const usb_host_config_t host_config = {
        .skip_phy_setup = false,
        .root_port_unpowered = false,
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
        .peripheral_map = BIT1,
    };
    esp_err_t result = usb_host_install(&host_config);
    if (result != ESP_OK) {
        s_status.start_errors++;
        return diag_prepare_result(result, 4u);
    }
    s_status.host_installed = true;
    if (xTaskCreate(host_event_task, "tx_usb_host", TX_USB_HOST_TASK_STACK,
                    NULL, TX_USB_HOST_TASK_PRIORITY, &s_host_task) != pdPASS) {
        (void)usb_host_uninstall();
        s_status.host_installed = false;
        s_status.start_errors++;
        return diag_prepare_result(ESP_ERR_NO_MEM, 5u);
    }
    const cdc_acm_host_driver_config_t driver_config = {
        .driver_task_stack_size = TX_USB_CDC_TASK_STACK,
        .driver_task_priority = TX_USB_CDC_TASK_PRIORITY,
        .xCoreID = 0,
        .new_dev_cb = usb_device_seen,
    };
    result = cdc_acm_host_install(&driver_config);
    if (result != ESP_OK) {
        vTaskDelete(s_host_task);
        s_host_task = NULL;
        (void)usb_host_uninstall();
        s_status.host_installed = false;
        s_status.start_errors++;
        return diag_prepare_result(result, 6u);
    }
    s_status.cdc_driver_installed = true;
    s_worker_task = xTaskCreateStatic(tx_usb_worker, "tx_usb_maint",
                                      TX_USB_WORKER_STACK, NULL,
                                      TX_USB_WORKER_PRIORITY,
                                      s_worker_task_stack,
                                      &s_worker_task_state);
    if (s_worker_task == NULL) {
        (void)cdc_acm_host_uninstall();
        s_status.cdc_driver_installed = false;
        vTaskDelete(s_host_task);
        s_host_task = NULL;
        (void)usb_host_uninstall();
        s_status.host_installed = false;
        s_status.start_errors++;
        return diag_prepare_result(ESP_ERR_NO_MEM, 7u);
    }
    s_status.runtime_started = true;
    s_status.session = s_session.status;
    return diag_prepare_result(ESP_OK, 8u);
}

esp_err_t slashvibe_tx_usb_runtime_init(void)
{
    const esp_err_t result = slashvibe_tx_usb_runtime_prepare();
    if(result != ESP_OK) return result;

    const bool was_activated = atomic_exchange(&s_activated, true);
    portENTER_CRITICAL(&s_lock);
    s_status.activated = true;
    portEXIT_CRITICAL(&s_lock);
    if (!was_activated) diag_record(SLASHVIBE_TX_USB_DIAG_ACTIVATE, ESP_OK, 0u);
    if(s_worker_task != NULL) xTaskNotifyGive(s_worker_task);
    return ESP_OK;
}

esp_err_t slashvibe_tx_usb_runtime_stop(void)
{
    if (!s_status.runtime_started) return ESP_ERR_INVALID_STATE;
    atomic_store(&s_stop_requested, true);
    atomic_store(&s_activated, false);
    s_status.activated = false;
    if (s_worker_task != NULL) xTaskNotifyGive(s_worker_task);
    portENTER_CRITICAL(&s_lock);
    slashvibe_tx_usb_session_stop(&s_session);
    s_status.session = s_session.status;
    portEXIT_CRITICAL(&s_lock);
    return ESP_OK;
}

esp_err_t slashvibe_tx_usb_runtime_request_ping(void)
{
    if (!s_status.runtime_started || atomic_load(&s_stop_requested)) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint32_t request = 1u;
    if (xQueueSend(s_ping_queue, &request, 0u) != pdTRUE) {
        portENTER_CRITICAL(&s_lock);
        s_status.ping_queue_full++;
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NO_MEM;
    }
    xTaskNotifyGive(s_worker_task);
    return ESP_OK;
}

esp_err_t bsp_mic_tx_usb_probe_ping(uint32_t timeout_ms, bsp_mic_tx_usb_ping_receipt_t *out)
{
    if(!out || !timeout_ms || timeout_ms > 15000) return ESP_ERR_INVALID_ARG;
    *out = (bsp_mic_tx_usb_ping_receipt_t){0};
    portENTER_CRITICAL(&s_lock);
    if(s_ping_probe.claimed || s_session.status.ping_pending) {
        portEXIT_CRITICAL(&s_lock);return ESP_ERR_NOT_FINISHED;
    }
    if(!s_status.runtime_started || !s_session.status.protocol_ready || !s_session.status.enumerated ||
       atomic_load(&s_stop_requested) || atomic_load(&s_close_pending) || atomic_load(&s_disconnect_pending)) {
        portEXIT_CRITICAL(&s_lock);return ESP_ERR_INVALID_STATE;
    }
    if(++s_ping_probe_next < 3) s_ping_probe_next = 3;
    uint32_t request = s_ping_probe_next;
    s_ping_probe.receipt = (bsp_mic_tx_usb_ping_receipt_t){.request_id = request,
        .generation = s_session.status.enumerations, .disconnects = s_session.status.disconnects};
    s_ping_probe.deadline_us = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    s_ping_probe.claimed = true;s_ping_probe.finished = false;s_ping_probe.sent = false;
    s_ping_probe.result = ESP_ERR_NOT_FINISHED;
    portEXIT_CRITICAL(&s_lock);
    if(xQueueSend(s_ping_queue, &request, 0) != pdTRUE) {
        portENTER_CRITICAL(&s_lock);
        s_ping_probe.claimed = false;
        s_status.ping_queue_full++;
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NOT_FINISHED;
    }
    xTaskNotifyGive(s_worker_task);
    for(;;) {
        portENTER_CRITICAL(&s_lock);
        ping_probe_progress();
        bool finished = s_ping_probe.finished;
        esp_err_t result = s_ping_probe.result;
        if(finished) { *out = s_ping_probe.receipt;s_ping_probe.claimed = false; }
        portEXIT_CRITICAL(&s_lock);
        if(finished) return result;
        vTaskDelay(1);
    }
}

esp_err_t bsp_mic_tx_usb_control_exchange(const slashvibe_tx_usb_control_frame_t *request,
    uint32_t deadline_ms, uint32_t generation, bool (*is_current)(uint32_t),
    slashvibe_tx_usb_control_frame_t *reply, bool *issued)
{
    if (issued) {
        *issued = false;
    }
    if (!request || !reply || !issued || !is_current ||
        !slashvibe_tx_usb_control_valid(request)) {
        return ESP_ERR_INVALID_ARG;
    }
    const int64_t now_us = esp_timer_get_time();
    const int32_t remaining_ms = (int32_t)(deadline_ms - (uint32_t)(now_us / 1000));
    if (remaining_ms <= 0) {
        return ESP_ERR_TIMEOUT;
    }
    if (remaining_ms > BSP_MIC_TX_USB_CONTROL_MAX_TIMEOUT_MS) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!is_current(generation) || !s_platform.other_maintenance_active) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_platform.other_maintenance_active()) {
        return ESP_ERR_NOT_FINISHED;
    }
    portENTER_CRITICAL(&s_lock);
    if (!control_session_ready() || link_closing()) {
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    if (s_control.id || s_status.pair_active || s_pair_inflight || s_ota_active ||
        s_ota_pending || (uint64_t)now_us < s_ota_query_until_us ||
        s_session.status.shipping.maintenance_blocked ||
        (request->payload[0] == SLASHVIBE_TX_USB_PING_REQUEST && s_session.control.guard_token)) {
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NOT_FINISHED;
    }
    if (++s_control_next == 0) {
        ++s_control_next;
    }
    s_control.id = s_control_next;
    s_control.host_generation = generation;
    s_control.is_current = is_current;
    s_control.enumerations = s_session.status.enumerations;
    s_control.ping_timeouts = s_session.status.ping_timeouts;
    s_control.deadline_us = (now_us / 1000 + remaining_ms) * 1000;
    s_control.issued = false;
    s_control.result = ESP_ERR_NOT_FINISHED;
    s_control.request = *request;
    portEXIT_CRITICAL(&s_lock);
    xTaskNotifyGive(s_worker_task);

    for (;;) {
        const bool current = is_current(generation);
        portENTER_CRITICAL(&s_lock);
        esp_err_t result = s_control.result;
        if (!current) {
            result = ESP_ERR_INVALID_STATE;
        } else if (result == ESP_OK) {
            *reply = s_control.reply;
        } else if (!control_same_session() || (!s_control.issued && link_closing())) {
            result = ESP_ERR_INVALID_STATE;
        } else if (esp_timer_get_time() >= s_control.deadline_us) {
            result = ESP_ERR_TIMEOUT;
        }
        if (result != ESP_ERR_NOT_FINISHED) {
            *issued = s_control.issued;
            s_control.id = 0;
            s_session.control.sequence = 0;
            portEXIT_CRITICAL(&s_lock);
            return result;
        }
        portEXIT_CRITICAL(&s_lock);
        vTaskDelay(1);
    }
}

esp_err_t slashvibe_tx_usb_runtime_request_log(void)
{
    if (!s_platform.write_formatted) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (s_platform.other_maintenance_active && s_platform.other_maintenance_active()) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&s_lock);
    const uint64_t now = esp_timer_get_time();
    const bool ready = s_status.runtime_started && s_session.ac710_compat &&
        s_session.status.protocol_ready && !atomic_load(&s_stop_requested) &&
        !atomic_load(&s_close_pending) && !atomic_load(&s_disconnect_pending) &&
        !s_status.pair_active && !s_ota_active && !s_ota_pending && now >= s_ota_query_until_us &&
        now >= s_log_queued_until_us && !s_session.log_rx_count &&
        (!s_session.log_replies_left || now >= s_session.log_deadline_us);
    if (ready) {
        s_log_queued_until_us = now + 1000000u;
    }
    portEXIT_CRITICAL(&s_lock);
    if (!ready) return ESP_ERR_INVALID_STATE;
    xTaskNotifyGive(s_worker_task);
    return ESP_OK;
}

esp_err_t slashvibe_tx_usb_runtime_send_ota(const uint8_t *payload,
                                            uint16_t payload_length)
{
    return slashvibe_tx_usb_runtime_send_ota_tracked(payload, payload_length, NULL);
}

esp_err_t slashvibe_tx_usb_runtime_send_ota_tracked(const uint8_t *payload,
    uint16_t payload_length, uint32_t *request_id)
{
    if (payload == NULL || payload_length == 0u ||
        payload_length > SLASHVIBE_AW_UART_OTA_TX_MAX_PAYLOAD) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_status.runtime_started || atomic_load(&s_stop_requested)) {
        return ESP_ERR_INVALID_STATE;
    }
    tx_usb_ota_request_t request = {.length = payload_length};
    memcpy(request.payload, payload, payload_length);
    portENTER_CRITICAL(&s_lock);
    if (s_control.id || !s_session.status.protocol_ready ||
        s_session.status.shipping.maintenance_blocked || s_status.pair_active || s_pair_inflight ||
        atomic_load(&s_close_pending) || atomic_load(&s_disconnect_pending)) {
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    /* Reserve under the same lock as pair_claim; queue submission itself is
     * outside the spinlock and cannot race a new pair lease. */
    s_ota_pending++;
    if (++s_ota_next_request_id == 0u) ++s_ota_next_request_id;
    request.request_id = s_ota_next_request_id;
    request.tracked = request_id != NULL;
    request.disconnects = s_session.status.disconnects;
    request.deadline_us = (uint64_t)esp_timer_get_time() +
                         (uint64_t)SV_MIC_OTA_QUEUE_TIMEOUT_MS * 1000u;
    portEXIT_CRITICAL(&s_lock);
    if (xQueueSend(s_ota_queue, &request, 0u) != pdTRUE) {
        portENTER_CRITICAL(&s_lock);
        s_ota_pending--;
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NO_MEM;
    }
    xTaskNotifyGive(s_worker_task);
    if (request_id != NULL) *request_id = request.request_id;
    return ESP_OK;
}

esp_err_t slashvibe_tx_usb_runtime_pair_claim(void)
{
#if CONFIG_SLASHVIBE_TX_USB_AC710_COMPAT
    portENTER_CRITICAL(&s_lock);
    if (!s_status.runtime_started || atomic_load(&s_stop_requested) ||
        s_control.id || s_status.pair_active || s_pair_inflight || s_ota_active || s_ota_pending != 0u ||
        s_session.status.shipping.maintenance_blocked ||
        (uint64_t)esp_timer_get_time() < s_ota_query_until_us) {
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    s_status.pair_active = true;
    s_pair_generation++;
    portEXIT_CRITICAL(&s_lock);
    return ESP_OK;
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

void slashvibe_tx_usb_runtime_pair_release(void)
{
    portENTER_CRITICAL(&s_lock);
    s_status.pair_active = false;
    s_pair_generation++;
    portEXIT_CRITICAL(&s_lock);
}

esp_err_t slashvibe_tx_usb_runtime_send_pair(const uint8_t payload[8])
{
#if CONFIG_SLASHVIBE_TX_USB_AC710_COMPAT
    if (payload == NULL) return ESP_ERR_INVALID_ARG;
    tx_usb_pair_request_t request;
    portENTER_CRITICAL(&s_lock);
    const bool ready = s_status.pair_active && s_session.status.protocol_ready &&
                       !atomic_load(&s_stop_requested);
    request.generation = s_pair_generation;
    portEXIT_CRITICAL(&s_lock);
    if (!ready) return ESP_ERR_INVALID_STATE;
    memcpy(request.payload, payload, 8u);
    if (xQueueSend(s_pair_queue, &request, 0u) != pdTRUE) {
        portENTER_CRITICAL(&s_lock);
        s_status.pair_queue_full++;
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NO_MEM;
    }
    xTaskNotifyGive(s_worker_task);
    return ESP_OK;
#else
    (void)payload;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

void slashvibe_tx_usb_runtime_set_pair_callback(
    slashvibe_tx_usb_pair_cb_t callback, void *context)
{
    portENTER_CRITICAL(&s_lock);
    s_pair_callback = callback;
    s_pair_context = context;
    portEXIT_CRITICAL(&s_lock);
}

esp_err_t slashvibe_tx_usb_runtime_request_shipping(uint8_t operation)
{
    if (!SLASHVIBE_TX_USB_SHIPPING_SUPPORTED) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (operation > SLASHVIBE_TX_USB_SHIP_CANCEL) return ESP_ERR_INVALID_ARG;
    if (s_platform.other_maintenance_active == NULL || s_platform.other_maintenance_active())
        return ESP_ERR_INVALID_STATE;
    const uint64_t now_us = (uint64_t)esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    if (!s_session.ac710_compat) {
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NOT_SUPPORTED;
    }
    const bool accepted = !s_control.id && s_status.runtime_started &&
        !atomic_load(&s_stop_requested) && !atomic_load(&s_close_pending) &&
        !atomic_load(&s_disconnect_pending) && !s_status.pair_active &&
        !s_pair_inflight && !s_ota_active && s_ota_pending == 0u &&
        now_us >= s_ota_query_until_us &&
        slashvibe_tx_usb_session_request_shipping(&s_session, operation, now_us);
    portEXIT_CRITICAL(&s_lock);
    if (!accepted) return ESP_ERR_INVALID_STATE;
    xTaskNotifyGive(s_worker_task);
    return ESP_OK;
}

void slashvibe_tx_usb_runtime_set_ota_status_callback(
    slashvibe_tx_usb_ota_status_cb_t callback,
    void *context)
{
    portENTER_CRITICAL(&s_lock);
    s_ota_status_callback = callback;
    s_ota_status_context = context;
    portEXIT_CRITICAL(&s_lock);
}

void slashvibe_tx_usb_runtime_get_status(
    slashvibe_tx_usb_runtime_status_t *status)
{
    if (status == NULL) return;
    portENTER_CRITICAL(&s_lock);
    s_status.session = s_session.status;
    *status = s_status;
    portEXIT_CRITICAL(&s_lock);
}

void slashvibe_tx_usb_runtime_get_dock(slashvibe_tx_usb_dock_t *out)
{
    if (out == NULL) return;
    portENTER_CRITICAL(&s_lock);
    *out = s_dock.dock;
    portEXIT_CRITICAL(&s_lock);
}

void slashvibe_tx_usb_runtime_get_diag(slashvibe_tx_usb_diag_summary_t *out)
{
    if (out == NULL) return;
    portENTER_CRITICAL(&s_lock);
    *out = s_diag.summary;
    portEXIT_CRITICAL(&s_lock);
    out->internal_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    out->internal_largest = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
}

bool slashvibe_tx_usb_runtime_read_diag_event(uint32_t sequence,
                                            slashvibe_tx_usb_diag_event_t *out)
{
    if (out == NULL) return false;
    portENTER_CRITICAL(&s_lock);
    const bool valid = sequence >= s_diag.summary.first_sequence &&
                       sequence < s_diag.summary.next_sequence;
    if (valid) *out = s_diag.ring[sequence % SLASHVIBE_TX_USB_DIAG_EVENTS];
    portEXIT_CRITICAL(&s_lock);
    return valid;
}

bool slashvibe_tx_usb_runtime_read_first_open(bool no_mem,
                                            slashvibe_tx_usb_diag_event_t *out)
{
    if (out == NULL) return false;
    portENTER_CRITICAL(&s_lock);
    const bool valid = no_mem ? s_diag.summary.first_no_mem_valid :
                               s_diag.summary.first_open_valid;
    if (valid) *out = no_mem ? s_diag.first_no_mem : s_diag.first_open;
    portEXIT_CRITICAL(&s_lock);
    return valid;
}

void slashvibe_tx_usb_runtime_get_descriptor(slashvibe_tx_usb_diag_descriptor_t *out)
{
    if (out == NULL) return;
    portENTER_CRITICAL(&s_lock);
    *out = s_diag.descriptor;
    portEXIT_CRITICAL(&s_lock);
}

size_t slashvibe_tx_usb_runtime_read_descriptor(uint32_t generation, bool config,
                                              size_t offset, uint8_t *out,
                                              size_t capacity)
{
    if (out == NULL || capacity == 0u) return 0u;
    if (capacity > SLASHVIBE_TX_USB_DIAG_READ_BYTES)
        capacity = SLASHVIBE_TX_USB_DIAG_READ_BYTES;
    portENTER_CRITICAL(&s_lock);
    const size_t length = config ? s_diag.descriptor.config_stored :
                                   s_diag.descriptor.device_stored;
    size_t copied = 0u;
    if (generation == s_diag.descriptor.generation && offset < length) {
        copied = length - offset;
        if (copied > capacity) copied = capacity;
        memcpy(out, (config ? s_diag.config : s_diag.device) + offset, copied);
    }
    portEXIT_CRITICAL(&s_lock);
    return copied;
}

const char *slashvibe_tx_usb_runtime_open_stage_name(uint32_t stage)
{
    return cdc_acm_host_open_stage_name(stage);
}

#else

esp_err_t slashvibe_tx_usb_runtime_request_shipping(uint8_t operation)
{ (void)operation; return ESP_ERR_NOT_SUPPORTED; }

void slashvibe_tx_usb_runtime_get_diag(slashvibe_tx_usb_diag_summary_t *out)
{ if (out != NULL) memset(out, 0, sizeof(*out)); }
bool slashvibe_tx_usb_runtime_read_diag_event(uint32_t sequence,
                                            slashvibe_tx_usb_diag_event_t *out)
{ (void)sequence; (void)out; return false; }
bool slashvibe_tx_usb_runtime_read_first_open(bool no_mem,
                                            slashvibe_tx_usb_diag_event_t *out)
{ (void)no_mem; (void)out; return false; }
void slashvibe_tx_usb_runtime_get_descriptor(slashvibe_tx_usb_diag_descriptor_t *out)
{ if (out != NULL) memset(out, 0, sizeof(*out)); }
size_t slashvibe_tx_usb_runtime_read_descriptor(uint32_t generation, bool config,
                                              size_t offset, uint8_t *out,
                                              size_t capacity)
{ (void)generation; (void)config; (void)offset; (void)out; (void)capacity; return 0u; }
const char *slashvibe_tx_usb_runtime_open_stage_name(uint32_t stage)
{ (void)stage; return "DISABLED"; }

esp_err_t slashvibe_tx_usb_runtime_pair_claim(void) { return ESP_ERR_NOT_SUPPORTED; }
void slashvibe_tx_usb_runtime_pair_release(void) {}
esp_err_t slashvibe_tx_usb_runtime_send_pair(const uint8_t payload[8])
{ (void)payload; return ESP_ERR_NOT_SUPPORTED; }
void slashvibe_tx_usb_runtime_set_pair_callback(slashvibe_tx_usb_pair_cb_t callback,
                                               void *context)
{ (void)callback; (void)context; }

esp_err_t slashvibe_tx_usb_runtime_init(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t slashvibe_tx_usb_runtime_prepare(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t slashvibe_tx_usb_runtime_stop(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t slashvibe_tx_usb_runtime_request_ping(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

bool bsp_mic_tx_usb_control_connected(void)
{
    return false;
}

esp_err_t bsp_mic_tx_usb_control_exchange(const slashvibe_tx_usb_control_frame_t *request,
    uint32_t deadline_ms, uint32_t generation, bool (*is_current)(uint32_t),
    slashvibe_tx_usb_control_frame_t *reply, bool *issued)
{
    (void)request;
    (void)deadline_ms;
    (void)generation;
    (void)is_current;
    (void)reply;
    if (issued) {
        *issued = false;
    }
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t bsp_mic_tx_usb_probe_ping(uint32_t timeout_ms, bsp_mic_tx_usb_ping_receipt_t *out)
{
    (void)timeout_ms;
    if(out) *out = (bsp_mic_tx_usb_ping_receipt_t){0};
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t slashvibe_tx_usb_runtime_request_log(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t slashvibe_tx_usb_runtime_send_ota(const uint8_t *payload,
                                            uint16_t payload_length)
{
    (void)payload;
    (void)payload_length;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t slashvibe_tx_usb_runtime_send_ota_tracked(const uint8_t *payload,
    uint16_t payload_length, uint32_t *request_id)
{
    (void)payload;
    (void)payload_length;
    (void)request_id;
    return ESP_ERR_NOT_SUPPORTED;
}

void slashvibe_tx_usb_runtime_set_ota_status_callback(
    slashvibe_tx_usb_ota_status_cb_t callback,
    void *context)
{
    (void)callback;
    (void)context;
}

void slashvibe_tx_usb_runtime_get_status(
    slashvibe_tx_usb_runtime_status_t *status)
{
    if (status == NULL) return;
    memset(status, 0, sizeof(*status));
    status->usb_device_speed = UINT8_MAX;
    status->session.state = SLASHVIBE_TX_USB_STATE_DISABLED;
}

void slashvibe_tx_usb_runtime_get_dock(slashvibe_tx_usb_dock_t *out)
{
    if (out == NULL) return;
    *out = (slashvibe_tx_usb_dock_t){.state = SLASHVIBE_TX_USB_DOCK_UNKNOWN};
}

#endif
