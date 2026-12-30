#pragma once

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

typedef int esp_err_t;
enum { ESP_OK, ESP_ERR_INVALID_ARG, ESP_ERR_INVALID_STATE, ESP_ERR_TIMEOUT };
#define ESP_LOGW(tag, ...) ((void)(tag))
#define ESP_LOGE(tag, ...) ((void)(tag))
#define esp_timer_get_time() 0
#define esp_get_free_heap_size() 0U
#define heap_caps_malloc(size, caps) malloc(size)
#define heap_caps_free free

typedef unsigned portMUX_TYPE, StaticTask_t, StaticSemaphore_t;
typedef uint32_t StackType_t;
typedef StaticTask_t *TaskHandle_t;
typedef StaticSemaphore_t *SemaphoreHandle_t;
#define portMUX_INITIALIZER_UNLOCKED 0
#define taskENTER_CRITICAL(lock) assert((*(lock))++ == 0U)
#define taskEXIT_CRITICAL(lock) assert(--(*(lock)) == 0U)
#define pdTRUE 1
#define portTICK_PERIOD_MS 1U
#define pdMS_TO_TICKS(ms) (ms)
#define xTaskGetTickCount() 0U
#define xTaskNotifyGive(task) ((void)(task))
#define ulTaskNotifyTake(clear, timeout) 0U
#define xTaskCreateStatic(fn, name, size, arg, priority, stack, state) \
    ((void)(fn), (void)(stack), (state))
#define xSemaphoreCreateMutexStatic(storage) (storage)
#define xSemaphoreGive(lock) assert(--(*(lock)) == 0U)
bool xSemaphoreTake(SemaphoreHandle_t lock, uint32_t timeout_ms);
