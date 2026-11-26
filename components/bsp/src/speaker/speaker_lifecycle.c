#include "speaker_internal.h"

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

sv_speaker_state_t sv_speaker_state;
static StaticSemaphore_t operation_storage;
static SemaphoreHandle_t operation;
static portMUX_TYPE creation_lock = portMUX_INITIALIZER_UNLOCKED;

bool sv_speaker_wait(int64_t deadline)
{
    if(esp_timer_get_time() >= deadline) return false;
    vTaskDelay(1);
    return esp_timer_get_time() < deadline;
}

esp_err_t sv_speaker_lock(uint32_t timeout_ms, int64_t *deadline)
{
    if(timeout_ms == UINT32_MAX) return ESP_ERR_INVALID_ARG;
    *deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    taskENTER_CRITICAL(&creation_lock);
    if(!operation) operation = xSemaphoreCreateMutexStatic(&operation_storage);
    taskEXIT_CRITICAL(&creation_lock);
    if(!operation) return ESP_ERR_NO_MEM;
    if(xSemaphoreTake(operation, pdMS_TO_TICKS(timeout_ms)) != pdTRUE)
        return timeout_ms ? ESP_ERR_TIMEOUT : ESP_ERR_NOT_FINISHED;
    return ESP_OK;
}

void sv_speaker_unlock(esp_err_t result)
{
    sv_speaker_state.last_error = result;
    (void)xSemaphoreGive(operation);
}

esp_err_t sv_speaker_init(void)
{
    int64_t deadline;
    esp_err_t result = sv_speaker_lock(0, &deadline);
    if(result != ESP_OK) return result;
    if(!sv_speaker_state.ready) {
        result = sv_speaker_hw_destroy();
        if(result == ESP_OK) result = sv_speaker_hw_prepare();
    }
    sv_speaker_unlock(result);
    return result;
}

esp_err_t sv_speaker_deinit(void)
{
    int64_t deadline;
    esp_err_t result = sv_speaker_lock(0, &deadline);
    if(result != ESP_OK) return result;
    result = sv_speaker_state.session ? ESP_ERR_NOT_FINISHED : sv_speaker_hw_destroy();
    sv_speaker_unlock(result);
    return result;
}

esp_err_t sv_speaker_status(sv_speaker_status_t *out)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    int64_t deadline;
    esp_err_t result = sv_speaker_lock(0, &deadline);
    if(result != ESP_OK) return result;
    *out = (sv_speaker_status_t){
        .ready = sv_speaker_state.ready,
        .playing = sv_speaker_state.session != 0,
        .active_session = sv_speaker_state.session,
        .last_error = sv_speaker_state.last_error,
    };
    (void)xSemaphoreGive(operation);
    return ESP_OK;
}
