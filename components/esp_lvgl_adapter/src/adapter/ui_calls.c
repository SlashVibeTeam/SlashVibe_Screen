#include "esp_lv_adapter_ui.h"
#include "ui_calls.h"
#include "esp_lv_adapter.h"
#include "esp_timer.h"
#include <string.h>

/* There is only one waiting/execution slot, and the data is still held by this module after the caller's timeout. */
typedef enum { IDLE, QUEUED, RUNNING, DONE, ABANDONED } ui_call_phase_t;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static struct {
    bool accepting, started;
    ui_call_phase_t phase;
    uint32_t sequence;
    esp_lv_adapter_ui_callback_t callback;
    size_t size;
    union { max_align_t alignment; unsigned char bytes[ESP_LV_ADAPTER_UI_ARGUMENT_MAX]; } args;
    esp_err_t result;
} s_call;

esp_err_t adapter_ui_calls_start(void)
{
    taskENTER_CRITICAL(&s_lock);
    if(s_call.phase == RUNNING || s_call.phase == ABANDONED) {
        taskEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NOT_FINISHED;
    }
    ++s_call.sequence;
    s_call.phase = IDLE;
    s_call.accepting = true;
    taskEXIT_CRITICAL(&s_lock);
    return ESP_OK;
}

esp_err_t adapter_ui_calls_stop(void)
{
    taskENTER_CRITICAL(&s_lock);
    if(s_call.phase == RUNNING || s_call.phase == ABANDONED) {
        taskEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NOT_FINISHED;
    }
    s_call.accepting = false;
    if(s_call.phase == QUEUED) {
        s_call.result = ESP_ERR_INVALID_STATE;
        s_call.phase = DONE;
    }
    taskEXIT_CRITICAL(&s_lock);
    return ESP_OK;
}

void adapter_ui_calls_cancel_queued(void)
{
    taskENTER_CRITICAL(&s_lock);
    if(s_call.phase == QUEUED) {
        s_call.result = ESP_ERR_INVALID_STATE;
        s_call.phase = DONE;
    }
    taskEXIT_CRITICAL(&s_lock);
}

bool adapter_ui_calls_pending(void)
{
    taskENTER_CRITICAL(&s_lock);
    bool pending = s_call.phase == QUEUED;
    taskEXIT_CRITICAL(&s_lock);
    return pending;
}

void adapter_ui_calls_process(void)
{
    if(xTaskGetCurrentTaskHandle() != adapter_ui_owner() || !adapter_ui_calls_pending()) return;
    if(esp_lv_adapter_lock(0) != ESP_OK) return;
    taskENTER_CRITICAL(&s_lock);
    if(s_call.phase != QUEUED) {
        taskEXIT_CRITICAL(&s_lock);
        esp_lv_adapter_unlock();
        return;
    }
    s_call.phase = RUNNING;
    s_call.started = true;
    esp_lv_adapter_ui_callback_t callback = s_call.callback;
    const void *arguments = s_call.size ? s_call.args.bytes : NULL;
    taskEXIT_CRITICAL(&s_lock);
    esp_err_t result = callback(arguments);
    taskENTER_CRITICAL(&s_lock);
    s_call.result = result;
    s_call.phase = s_call.phase == ABANDONED ? IDLE : DONE;
    taskEXIT_CRITICAL(&s_lock);
    esp_lv_adapter_unlock();
}

esp_err_t esp_lv_adapter_execute_ui(esp_lv_adapter_ui_callback_t callback,
                                    const void *arguments, size_t argument_size,
                                    uint32_t timeout_ms, esp_lv_adapter_ui_result_t *outcome)
{
    if(outcome != NULL) *outcome = (esp_lv_adapter_ui_result_t){0};
    if(callback == NULL || (argument_size != 0 && arguments == NULL) ||
       argument_size > ESP_LV_ADAPTER_UI_ARGUMENT_MAX || timeout_ms == 0 || timeout_ms == UINT32_MAX)
        return ESP_ERR_INVALID_ARG;
    TaskHandle_t owner = adapter_ui_owner();
    if(owner == NULL) return ESP_ERR_INVALID_STATE;
    if(xTaskGetCurrentTaskHandle() == owner) {
        esp_err_t lock_result = esp_lv_adapter_lock(0);
        if(lock_result != ESP_OK) return lock_result;
        if(outcome != NULL) outcome->started = true;
        esp_err_t result = callback(argument_size ? arguments : NULL);
        esp_lv_adapter_unlock();
        return result;
    }
    const int64_t start_us = esp_timer_get_time();
    taskENTER_CRITICAL(&s_lock);
    if(!s_call.accepting || adapter_ui_owner() != owner) {
        taskEXIT_CRITICAL(&s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    if(s_call.phase != IDLE) {
        taskEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NOT_FINISHED;
    }
    const uint32_t sequence = ++s_call.sequence;
    s_call.callback = callback;
    s_call.started = false;
    s_call.size = argument_size;
    if(argument_size) memcpy(s_call.args.bytes, arguments, argument_size);
    s_call.phase = QUEUED;
    /* The notification does not block; the "stop" cannot be revoked before the same lock is obtained. */
    xTaskNotifyGive(owner);
    taskEXIT_CRITICAL(&s_lock);
    for(;;) {
        taskENTER_CRITICAL(&s_lock);
        if(s_call.sequence != sequence) {
            taskEXIT_CRITICAL(&s_lock);
            return ESP_ERR_INVALID_STATE;
        }
        if(s_call.phase == DONE) {
            esp_err_t result = s_call.result;
            if(outcome != NULL) outcome->started = s_call.started;
            s_call.phase = IDLE;
            taskEXIT_CRITICAL(&s_lock);
            return result;
        }
        if((uint64_t)(esp_timer_get_time() - start_us) >= (uint64_t)timeout_ms * 1000U) {
            bool executing = s_call.phase == RUNNING;
            s_call.phase = executing ? ABANDONED : IDLE;
            if(outcome != NULL) { outcome->started = executing; outcome->pending = executing; }
            taskEXIT_CRITICAL(&s_lock);
            return ESP_ERR_TIMEOUT;
        }
        taskEXIT_CRITICAL(&s_lock);
        vTaskDelay(1);
    }
}
