#include "slashvibe_ac710_pair_runtime.h"

#include <string.h>
#include "sdkconfig.h"

static sv_mic_pair_platform_t s_pair_platform;
esp_err_t sv_mic_pair_configure_platform(const sv_mic_pair_platform_t *platform)
{
    if(platform == NULL || platform->system_update_active == NULL ||
       platform->controller_command_active == NULL) return ESP_ERR_INVALID_ARG;
    if(s_pair_platform.system_update_active != NULL) {
        return s_pair_platform.system_update_active == platform->system_update_active &&
               s_pair_platform.controller_command_active == platform->controller_command_active
                   ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_pair_platform = *platform;
    return ESP_OK;
}

#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT && CONFIG_SLASHVIBE_TX_USB_AC710_COMPAT && CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE
#include "slashvibe_mic_ota_channel.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "slashvibe_ac710_pair.h"
#include "slashvibe_mic_control_runtime.h"
#include "bsp/mic_tx_usb.h"

#define PAIR_QUEUE_DEPTH 8u
#define PAIR_WORKER_STACK_BYTES 4096u
#define PAIR_WORKER_PERIOD_MS 20u
#define PAIR_DEADLINE_MS 30000u

typedef struct {
    uint32_t started_ms;
    uint16_t transaction;
    uint32_t hall_range_mv;
} pair_request_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static slashvibe_ac710_pair_runtime_status_t s_status = {.state = SLASHVIBE_AC710_PAIR_RUNTIME_IDLE};
static bool s_initialized;
static bool s_initializing;
static bool s_overflow;
static StaticQueue_t s_request_queue_state;
static uint8_t s_request_queue_storage[sizeof(pair_request_t)];
static QueueHandle_t s_request_queue;
static StaticQueue_t s_usb_queue_state;
static uint8_t s_usb_queue_storage[PAIR_QUEUE_DEPTH * 8u];
static QueueHandle_t s_usb_queue;
static StaticTask_t s_worker_state;
static StackType_t s_worker_stack[PAIR_WORKER_STACK_BYTES / sizeof(StackType_t)];
static TaskHandle_t s_worker;
/* The coordinator and fields below belong exclusively to the worker. */
static slashvibe_ac710_pair_bridge_t s_bridge;
static pair_request_t s_request;
static bool s_working;
static bool s_waiting_usb;
static bool s_tx_lease;
static uint32_t s_rx_epoch;
static uint32_t s_rx_drops;
static uint32_t s_tx_disconnects;
static uint32_t s_tx_queue_full;
static uint32_t s_tx_queue_drops;
static uint32_t s_tx_parser_drops;
static uint32_t s_tx_errors;
static uint32_t s_request_started_ms;
static uint16_t s_last_transaction;

static uint32_t pair_now_ms(void)
{
    return (uint32_t)((uint64_t)esp_timer_get_time() / 1000u);
}

static bool pair_send(void *context, slashvibe_ac710_peer_t peer, const uint8_t payload[8])
{
    (void)context;
    if (!s_working || (uint32_t)(pair_now_ms() - s_request.started_ms) >= PAIR_DEADLINE_MS ||
        ((s_pair_platform.system_update_active == NULL || s_pair_platform.system_update_active()) || slashvibe_mic_ota_active())) return false;
    return (peer == SLASHVIBE_AC710_PEER_RX_UART ?
            slashvibe_mic_control_pair_send(payload) :
            slashvibe_tx_usb_runtime_send_pair(payload)) == ESP_OK;
}

static bool pair_usb_received(const uint8_t payload[8], void *context)
{
    (void)context;
    if (payload == NULL) return false;
    portENTER_CRITICAL(&s_lock);
    const bool active = s_status.active;
    portEXIT_CRITICAL(&s_lock);
    if (!active) return true; /* No automatic pairing from unsolicited USB input. */
    if (xQueueSend(s_usb_queue, payload, 0) == pdPASS) return true;
    portENTER_CRITICAL(&s_lock);
    ++s_status.queue_drops;
    s_overflow = true;
    portEXIT_CRITICAL(&s_lock);
    return false;
}

static void pair_finish(slashvibe_ac710_pair_failure_t failure, esp_err_t result)
{
    if (s_bridge.rx_complete) slashvibe_mic_control_tx_peer_rebound(s_rx_epoch);
    if (failure != SLASHVIBE_AC710_PAIR_FAILURE_NONE) {
        slashvibe_ac710_pair_bridge_transport_down(&s_bridge);
    }
    if (s_tx_lease) slashvibe_tx_usb_runtime_pair_release();
    s_tx_lease = false;
    s_working = false;
    s_waiting_usb = false;
    const uint32_t elapsed_ms = (uint32_t)(pair_now_ms() - s_request.started_ms);
    portENTER_CRITICAL(&s_lock);
    s_status.state = failure == SLASHVIBE_AC710_PAIR_FAILURE_NONE ?
        SLASHVIBE_AC710_PAIR_RUNTIME_COMPLETE : SLASHVIBE_AC710_PAIR_RUNTIME_ERROR;
    s_status.active = false;
    s_status.failure = failure;
    s_status.result = result;
    s_status.rx_confirmed = s_bridge.rx_complete;
    s_status.tx_confirmed = s_bridge.tx_complete;
    s_status.bridge_error = s_bridge.error;
    s_status.elapsed_ms = elapsed_ms;
    portEXIT_CRITICAL(&s_lock);
}

static void pair_begin(const pair_request_t *request)
{
    s_request = *request;
    s_working = true;
    s_waiting_usb = true;
    slashvibe_ac710_pair_bridge_init(&s_bridge, pair_send, NULL);
    xQueueReset(s_usb_queue);
    uint8_t stale[8];
    for (size_t i = 0u; i < PAIR_QUEUE_DEPTH; ++i) {
        if (!slashvibe_mic_control_pair_take(stale, 0u)) break;
    }
    portENTER_CRITICAL(&s_lock);
    s_overflow = false;
    portEXIT_CRITICAL(&s_lock);
    if (((s_pair_platform.system_update_active == NULL || s_pair_platform.system_update_active()) || slashvibe_mic_ota_active())) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_SCREEN_OTA, ESP_ERR_INVALID_STATE);
        return;
    }
    if (slashvibe_mic_control_exchange_active()) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_START, ESP_ERR_INVALID_STATE);
        return;
    }
    slashvibe_mic_control_runtime_stats_t rx;
    slashvibe_mic_control_runtime_get_stats(&rx);
    if (!rx.started || !rx.session_ready) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_TRANSPORT, ESP_ERR_INVALID_STATE);
        return;
    }
    s_rx_epoch = rx.connection_epoch;
    s_rx_drops = rx.pair_queue_overflows;
    esp_err_t result = slashvibe_tx_usb_runtime_init();
    if (result == ESP_OK) result = slashvibe_tx_usb_runtime_pair_claim();
    if (result != ESP_OK) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_START, result);
        return;
    }
    s_tx_lease = true;
    slashvibe_tx_usb_runtime_status_t tx;
    slashvibe_tx_usb_runtime_get_status(&tx);
    s_tx_disconnects = tx.session.disconnects;
    s_tx_queue_full = tx.pair_queue_full;
    s_tx_queue_drops = tx.pair_queue_drops;
    s_tx_parser_drops = tx.session.pair_queue_drops;
    s_tx_errors = tx.pair_tx_errors;
}

static void pair_worker_step(void)
{
    if (!s_working) return;
    const uint32_t now = pair_now_ms();
    if ((uint32_t)(now - s_request.started_ms) >= PAIR_DEADLINE_MS) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_TIMEOUT, ESP_ERR_TIMEOUT);
        return;
    }
    if (((s_pair_platform.system_update_active == NULL || s_pair_platform.system_update_active()) || slashvibe_mic_ota_active())) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_SCREEN_OTA, ESP_ERR_INVALID_STATE);
        return;
    }
    slashvibe_mic_control_runtime_stats_t rx;
    slashvibe_mic_control_runtime_get_stats(&rx);
    slashvibe_tx_usb_runtime_status_t tx;
    slashvibe_tx_usb_runtime_get_status(&tx);
    if (!rx.started || !rx.session_ready || rx.connection_epoch != s_rx_epoch ||
        !tx.runtime_started || tx.session.disconnects != s_tx_disconnects ||
        tx.pair_tx_errors != s_tx_errors ||
        tx.session.state == SLASHVIBE_TX_USB_STATE_POWER_FAULT ||
        tx.session.state == SLASHVIBE_TX_USB_STATE_STOPPED ||
        (!s_waiting_usb && !tx.session.protocol_ready)) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_TRANSPORT, ESP_ERR_INVALID_STATE);
        return;
    }
    portENTER_CRITICAL(&s_lock);
    const bool overflow = s_overflow;
    portEXIT_CRITICAL(&s_lock);
    if (overflow || rx.pair_queue_overflows != s_rx_drops ||
        tx.pair_queue_full != s_tx_queue_full || tx.pair_queue_drops != s_tx_queue_drops ||
        tx.session.pair_queue_drops != s_tx_parser_drops) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_QUEUE, ESP_ERR_NO_MEM);
        return;
    }
    if (s_waiting_usb) {
        if (!tx.session.protocol_ready) return;
        s_waiting_usb = false;
        if (!slashvibe_ac710_pair_bridge_start_with_hall_range(
                &s_bridge, s_request.transaction, now, s_request.hall_range_mv)) {
            pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_START, ESP_FAIL);
            return;
        }
    }
    uint8_t payload[8];
    for (size_t i = 0u; i < PAIR_QUEUE_DEPTH; ++i) {
        if (!slashvibe_mic_control_pair_take(payload, 0u)) break;
        slashvibe_ac710_pair_bridge_receive(&s_bridge, SLASHVIBE_AC710_PEER_RX_UART,
                                            payload, sizeof(payload), pair_now_ms());
    }
    for (size_t i = 0u; i < PAIR_QUEUE_DEPTH; ++i) {
        if (xQueueReceive(s_usb_queue, payload, 0) != pdPASS) break;
        slashvibe_ac710_pair_bridge_receive(&s_bridge, SLASHVIBE_AC710_PEER_TX_USB,
                                            payload, sizeof(payload), pair_now_ms());
    }
    /* OTA can begin while queued confirmations are drained. It takes
     * precedence over publishing COMPLETE, even when both replies arrived. */
    if (((s_pair_platform.system_update_active == NULL || s_pair_platform.system_update_active()) || slashvibe_mic_ota_active())) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_SCREEN_OTA, ESP_ERR_INVALID_STATE);
        return;
    }
    if ((uint32_t)(pair_now_ms() - s_request.started_ms) >= PAIR_DEADLINE_MS) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_TIMEOUT, ESP_ERR_TIMEOUT);
        return;
    }
    slashvibe_ac710_pair_bridge_tick(&s_bridge, pair_now_ms());
    if (s_bridge.state == SLASHVIBE_AC710_PAIR_COMPLETE) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_NONE, ESP_OK);
    } else if (s_bridge.state == SLASHVIBE_AC710_PAIR_ERROR) {
        pair_finish(SLASHVIBE_AC710_PAIR_FAILURE_PEER, ESP_FAIL);
    } else {
        portENTER_CRITICAL(&s_lock);
        s_status.state = SLASHVIBE_AC710_PAIR_RUNTIME_RUNNING;
        s_status.rx_confirmed = s_bridge.rx_complete;
        s_status.tx_confirmed = s_bridge.tx_complete;
        s_status.bridge_error = s_bridge.error;
        portEXIT_CRITICAL(&s_lock);
    }
}

static void pair_worker(void *argument)
{
    (void)argument;
    for (;;) {
        pair_request_t request;
        if (xQueueReceive(s_request_queue, &request, pdMS_TO_TICKS(PAIR_WORKER_PERIOD_MS)) == pdPASS) {
            pair_begin(&request);
        }
        pair_worker_step();
    }
}

esp_err_t slashvibe_ac710_pair_runtime_init(void)
{
    portENTER_CRITICAL(&s_lock);
    if (s_initialized || s_initializing) {
        const bool ready = s_initialized;
        portEXIT_CRITICAL(&s_lock);
        return ready ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_initializing = true;
    portEXIT_CRITICAL(&s_lock);
    s_request_queue = xQueueCreateStatic(1u, sizeof(pair_request_t), s_request_queue_storage, &s_request_queue_state);
    s_usb_queue = xQueueCreateStatic(PAIR_QUEUE_DEPTH, 8u, s_usb_queue_storage, &s_usb_queue_state);
    if (s_request_queue != NULL && s_usb_queue != NULL) {
        s_worker = xTaskCreateStatic(pair_worker, "ac710_pair", PAIR_WORKER_STACK_BYTES,
                                     NULL, 5u, s_worker_stack, &s_worker_state);
    }
    if (s_worker == NULL) {
        if (s_request_queue != NULL) vQueueDelete(s_request_queue);
        if (s_usb_queue != NULL) vQueueDelete(s_usb_queue);
        s_request_queue = NULL;
        s_usb_queue = NULL;
        portENTER_CRITICAL(&s_lock);
        s_initializing = false;
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NO_MEM;
    }
    slashvibe_tx_usb_runtime_set_pair_callback(pair_usb_received, NULL);
    portENTER_CRITICAL(&s_lock);
    s_status.state = SLASHVIBE_AC710_PAIR_RUNTIME_IDLE;
    s_initialized = true;
    s_initializing = false;
    portEXIT_CRITICAL(&s_lock);
    return ESP_OK;
}

esp_err_t slashvibe_ac710_pair_runtime_start(void)
{
    return slashvibe_ac710_pair_runtime_start_with_hall_range(0u);
}

esp_err_t slashvibe_ac710_pair_runtime_start_with_hall_range(uint32_t hall_range_mv)
{
    if (hall_range_mv > SLASHVIBE_AC710_PAIR_HALL_RANGE_MAX_MV) return ESP_ERR_INVALID_ARG;
    if (s_pair_platform.controller_command_active == NULL ||
        s_pair_platform.controller_command_active() || slashvibe_mic_control_exchange_active()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (((s_pair_platform.system_update_active == NULL || s_pair_platform.system_update_active()) || slashvibe_mic_ota_active())) return ESP_ERR_INVALID_STATE;
    const esp_err_t result = slashvibe_ac710_pair_runtime_init();
    if (result != ESP_OK) return result;
    pair_request_t request = {.started_ms = pair_now_ms(), .hall_range_mv = hall_range_mv};
    const uint16_t seed = (uint16_t)esp_random();
    portENTER_CRITICAL(&s_lock);
    if (s_status.active) {
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    /* Randomize the first transaction, then avoid repeating it on a new request. */
    request.transaction = s_last_transaction == 0u ? seed : (uint16_t)(s_last_transaction + 1u);
    if (request.transaction == 0u) request.transaction = 1u;
    s_last_transaction = request.transaction;
    const uint32_t drops = s_status.queue_drops;
    memset(&s_status, 0, sizeof(s_status));
    s_status.queue_drops = drops;
    s_status.state = SLASHVIBE_AC710_PAIR_RUNTIME_WAIT_USB;
    s_status.active = true;
    s_status.requested_hall_range_mv = hall_range_mv == 0u ?
        SLASHVIBE_AC710_PAIR_HALL_RANGE_DEFAULT_MV : hall_range_mv;
    s_request_started_ms = request.started_ms;
    portEXIT_CRITICAL(&s_lock);
    if (xQueueSend(s_request_queue, &request, 0) != pdPASS) {
        portENTER_CRITICAL(&s_lock);
        s_status.state = SLASHVIBE_AC710_PAIR_RUNTIME_ERROR;
        s_status.failure = SLASHVIBE_AC710_PAIR_FAILURE_QUEUE;
        s_status.result = ESP_ERR_NO_MEM;
        s_status.active = false;
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void slashvibe_ac710_pair_runtime_get_status(slashvibe_ac710_pair_runtime_status_t *status)
{
    if (status == NULL) return;
    const uint32_t now = pair_now_ms();
    portENTER_CRITICAL(&s_lock);
    *status = s_status;
    if (status->active) status->elapsed_ms = (uint32_t)(now - s_request_started_ms);
    portEXIT_CRITICAL(&s_lock);
}

#else
esp_err_t slashvibe_ac710_pair_runtime_init(void) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t slashvibe_ac710_pair_runtime_start(void) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t slashvibe_ac710_pair_runtime_start_with_hall_range(uint32_t hall_range_mv)
{
    (void)hall_range_mv;
    return ESP_ERR_NOT_SUPPORTED;
}
void slashvibe_ac710_pair_runtime_get_status(slashvibe_ac710_pair_runtime_status_t *status)
{
    if (status == NULL) return;
    memset(status, 0, sizeof(*status));
    status->state = SLASHVIBE_AC710_PAIR_RUNTIME_DISABLED;
    status->result = ESP_ERR_NOT_SUPPORTED;
}
#endif
