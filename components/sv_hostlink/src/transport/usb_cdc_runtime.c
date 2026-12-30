#include "usb_cdc_runtime.h"

#include <stdbool.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bsp/usb_device.h"


#define USB_CDC_RX_TASK_STACK 8192
#define USB_CDC_RX_TASK_PRIORITY 8
#define USB_CDC_RX_TASK_CORE_ID 0
#define USB_CDC_RX_WAIT_MS 10
#define USB_CDC_RX_DRAIN_BUDGET_BYTES 4096U

static const char *TAG = "usb_cdc";

static TaskHandle_t s_cdc_rx_task;
static uint32_t s_poll_wait_ms = USB_CDC_RX_WAIT_MS;
static usb_cdc_runtime_ops_t s_ops;
static void cdc_line_state(uint8_t itf, bool dtr, bool rts);
static void cdc_received(uint8_t itf);
static void *s_cdc_rx_user_ctx;
static portMUX_TYPE s_event_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_pending_events;
static bool s_hostlink_enable_pending;
static bool s_cdc_suspended;
static bool s_pending_saw_suspend;
static uint32_t s_power_revision;
static uint32_t s_connection_generation;
/* Only used by a single reader, remaining unchanged during the one-time synchronization receive. */
static uint32_t s_batch_generation;
static bool s_in_receive;
static uint32_t s_applied_power_revision;

enum {
    USB_CDC_RUNTIME_EVENT_PHYSICAL_DISCONNECT = 1U << 0,
    USB_CDC_RUNTIME_EVENT_HOSTLINK_TIMEOUT = 1U << 1,
};
static bool s_cdc_dtr;

static bool usb_cdc_runtime_suspended(void)
{
    taskENTER_CRITICAL(&s_event_mux);
    bool suspended = s_cdc_suspended;
    taskEXIT_CRITICAL(&s_event_mux);
    return suspended;
}

static void usb_cdc_runtime_apply_power_state(bool force)
{
    taskENTER_CRITICAL(&s_event_mux);
    uint32_t revision = s_power_revision;
    bool suspended = s_cdc_suspended;
    bool saw_suspend = s_pending_saw_suspend;
    s_pending_saw_suspend = false;
    taskEXIT_CRITICAL(&s_event_mux);
    if(force || revision != s_applied_power_revision) {
        s_applied_power_revision = revision;
        if(saw_suspend && !suspended) s_ops.set_suspended(true);
        s_ops.set_suspended(suspended);
    }
}

static uint32_t usb_cdc_runtime_take_pending_events(void)
{
    taskENTER_CRITICAL(&s_event_mux);
    uint32_t events = s_pending_events;
    s_pending_events = 0U;
    taskEXIT_CRITICAL(&s_event_mux);

    return events;
}

static bool usb_cdc_runtime_dtr_asserted(void)
{
    taskENTER_CRITICAL(&s_event_mux);
    bool asserted = s_cdc_dtr;
    taskEXIT_CRITICAL(&s_event_mux);

    return asserted;
}

static bool usb_cdc_runtime_hostlink_enable_pending(void)
{
    taskENTER_CRITICAL(&s_event_mux);
    bool pending = s_hostlink_enable_pending;
    taskEXIT_CRITICAL(&s_event_mux);
    return pending;
}

static void usb_cdc_runtime_set_hostlink_enable_pending(bool pending)
{
    taskENTER_CRITICAL(&s_event_mux);
    s_hostlink_enable_pending = pending;
    taskEXIT_CRITICAL(&s_event_mux);
}

static bool begin_rx_batch(void)
{
    taskENTER_CRITICAL(&s_event_mux);
    bool ready = !(s_pending_events & USB_CDC_RUNTIME_EVENT_PHYSICAL_DISCONNECT);
    s_batch_generation = s_connection_generation;
    taskEXIT_CRITICAL(&s_event_mux);
    return ready;
}

static bool batch_is_current(void *context)
{
    const uint32_t *generation = context;
    return *generation == usb_cdc_runtime_connection_generation();
}

void usb_cdc_runtime_limit_poll_wait(uint32_t delay_ms)
{
    if (delay_ms < s_poll_wait_ms) {
        s_poll_wait_ms = delay_ms;
    }
}

static void usb_cdc_rx_task(void *arg)
{
    (void)arg;

    uint8_t buf[512];
    while(1) {
        TickType_t wait = pdMS_TO_TICKS(s_poll_wait_ms);
        s_poll_wait_ms = USB_CDC_RX_WAIT_MS;
        (void)ulTaskNotifyTake(pdTRUE, wait ? wait : 1);
        uint32_t events = usb_cdc_runtime_take_pending_events();
        if((events & USB_CDC_RUNTIME_EVENT_PHYSICAL_DISCONNECT) != 0U) {
            s_ops.disconnect();
            events &= ~USB_CDC_RUNTIME_EVENT_PHYSICAL_DISCONNECT;
            if(!usb_cdc_runtime_dtr_asserted()) continue;
        }
        usb_cdc_runtime_apply_power_state(false);

        bool physical_disconnect = false;
        bool more_rx_pending = false;
        uint32_t drained = 0U;
        while(!usb_cdc_runtime_suspended() && bsp_usb_cdc_rx_available() > 0U) {
            /* The newly connected bytes will remain in the FIFO first, and the old half-frames of the previous connection will be cleared in the next round. */
            if(!begin_rx_batch()) {
                physical_disconnect = true;
                break;
            }
            more_rx_pending = true;
            uint32_t count = bsp_usb_cdc_rx_read_if(buf, sizeof(buf), batch_is_current,
                                                    &s_batch_generation);
            if(count == 0U) break;
            more_rx_pending = false;
            drained += count;
            if(s_batch_generation == usb_cdc_runtime_connection_generation()) {
                s_in_receive = true;
                s_ops.receive(buf, count, s_cdc_rx_user_ctx);
                s_in_receive = false;
            }
            events |= usb_cdc_runtime_take_pending_events();
            if((events & USB_CDC_RUNTIME_EVENT_PHYSICAL_DISCONNECT) != 0U) {
                s_ops.disconnect();
                physical_disconnect = true;
                break;
            }
            usb_cdc_runtime_apply_power_state(false);
            if(drained >= USB_CDC_RX_DRAIN_BUDGET_BYTES) {
                more_rx_pending = bsp_usb_cdc_rx_available() > 0U;
                break;
            }
        }
        if(physical_disconnect) continue;
        if((events & USB_CDC_RUNTIME_EVENT_HOSTLINK_TIMEOUT) != 0U) {
            s_ops.hostlink_timeout();
        }
        if(usb_cdc_runtime_hostlink_enable_pending() &&
           s_ops.try_enable_hostlink()) {
            usb_cdc_runtime_set_hostlink_enable_pending(false);
            usb_cdc_runtime_apply_power_state(true);
        }
        if(s_ops.poll) {
            s_ops.poll(s_cdc_rx_user_ctx);
        }
        if(more_rx_pending) {
            xTaskNotifyGive(s_cdc_rx_task);
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }
}

esp_err_t usb_cdc_runtime_start(const usb_cdc_runtime_ops_t *ops, void *user_ctx)
{
    if(ops == NULL || ops->receive == NULL || ops->disconnect == NULL || ops->set_suspended == NULL ||
       ops->hostlink_timeout == NULL || ops->try_enable_hostlink == NULL) return ESP_ERR_INVALID_ARG;
    if(s_cdc_rx_task != NULL) {
        return user_ctx == s_cdc_rx_user_ctx && ops->receive == s_ops.receive && ops->poll == s_ops.poll &&
               ops->disconnect == s_ops.disconnect && ops->set_suspended == s_ops.set_suspended &&
               ops->hostlink_timeout == s_ops.hostlink_timeout && ops->try_enable_hostlink == s_ops.try_enable_hostlink ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    const bsp_usb_cdc_rx_callbacks_t callbacks = {
        .received = cdc_received,
        .line_state = cdc_line_state,
        .reset = usb_cdc_runtime_notify_disconnect,
    };
    esp_err_t result = bsp_usb_cdc_rx_bind(&callbacks);
    if(result != ESP_OK) return result;
    s_ops = *ops;
    s_cdc_rx_user_ctx = user_ctx;

    if(!s_cdc_rx_task) {
        BaseType_t ok = xTaskCreatePinnedToCore(usb_cdc_rx_task,
                                                "usb_cdc_rx",
                                                USB_CDC_RX_TASK_STACK,
                                                NULL,
                                                USB_CDC_RX_TASK_PRIORITY,
                                                &s_cdc_rx_task,
                                                USB_CDC_RX_TASK_CORE_ID);
        if(ok != pdPASS) {
            s_cdc_rx_task = NULL;
            return ESP_ERR_NO_MEM;
        }
    }
    return ESP_OK;
}

void usb_cdc_runtime_notify_disconnect(void)
{
    taskENTER_CRITICAL(&s_event_mux);
    s_connection_generation++;
    s_cdc_dtr = false;
    s_cdc_suspended = false;
    s_pending_saw_suspend = false;
    s_power_revision++;
    s_pending_events |= USB_CDC_RUNTIME_EVENT_PHYSICAL_DISCONNECT;
    taskEXIT_CRITICAL(&s_event_mux);
    if(s_cdc_rx_task) xTaskNotifyGive(s_cdc_rx_task);
}

uint32_t usb_cdc_runtime_connection_generation(void)
{
    taskENTER_CRITICAL(&s_event_mux);
    uint32_t generation = s_connection_generation;
    taskEXIT_CRITICAL(&s_event_mux);
    return generation;
}

uint32_t usb_cdc_runtime_request_generation(void)
{
    return s_in_receive ? s_batch_generation : usb_cdc_runtime_connection_generation();
}

void usb_cdc_runtime_notify_suspended(bool suspended)
{
    taskENTER_CRITICAL(&s_event_mux);
    s_cdc_suspended = suspended;
    s_pending_saw_suspend |= suspended;
    s_power_revision++;
    taskEXIT_CRITICAL(&s_event_mux);
    if(s_cdc_rx_task) xTaskNotifyGive(s_cdc_rx_task);
}

void usb_cdc_runtime_notify_hostlink_timeout(void)
{
    taskENTER_CRITICAL(&s_event_mux);
    s_pending_events |= USB_CDC_RUNTIME_EVENT_HOSTLINK_TIMEOUT;
    taskEXIT_CRITICAL(&s_event_mux);
    if(s_cdc_rx_task) xTaskNotifyGive(s_cdc_rx_task);
}

esp_err_t usb_cdc_runtime_request_hostlink_enable(void)
{
    if(s_cdc_rx_task == NULL) return ESP_ERR_INVALID_STATE;
    usb_cdc_runtime_set_hostlink_enable_pending(true);
    xTaskNotifyGive(s_cdc_rx_task);
    return ESP_OK;
}

static void cdc_line_state(uint8_t itf, bool dtr, bool rts)
{
    ESP_LOGI(TAG, "CDC line state changed: itf=%u dtr=%d rts=%d", itf, dtr, rts);
    if(itf != 0U || !dtr) return;
    taskENTER_CRITICAL(&s_event_mux);
    bool changed = !s_cdc_dtr;
    s_cdc_dtr = true;
    taskEXIT_CRITICAL(&s_event_mux);
    if(changed && s_cdc_rx_task) xTaskNotifyGive(s_cdc_rx_task);
}

static void cdc_received(uint8_t itf)
{
    if(itf == 0U && s_cdc_rx_task) xTaskNotifyGive(s_cdc_rx_task);
}
