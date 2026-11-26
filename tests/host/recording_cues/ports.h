#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef int esp_err_t;
enum { ESP_OK, ESP_FAIL, ESP_ERR_INVALID_STATE, ESP_ERR_INVALID_ARG, ESP_ERR_INVALID_SIZE,
       ESP_ERR_TIMEOUT, ESP_ERR_NO_MEM, ESP_ERR_NOT_SUPPORTED };
#define ESP_LOGW(tag, ...) ((void)(tag))
#define ESP_RETURN_ON_ERROR(expr,tag,msg) do { int err = (expr); if(err) return err; } while(0)
#define CONFIG_SLASHVIBE_AUDIO_DIAG_ENABLE 1
#define EXT_RAM_BSS_ATTR
typedef uint32_t TickType_t, StackType_t;
typedef int StaticSemaphore_t, StaticTask_t, portMUX_TYPE;
typedef void *TaskHandle_t, *SemaphoreHandle_t;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
#define pdTRUE 1
#define pdMS_TO_TICKS(ms) (ms)
#define portMAX_DELAY UINT32_MAX
#define xSemaphoreTake(m,t) ((m) != 0)
#define xSemaphoreGive(m) ((void)(m))
#define xSemaphoreCreateMutexStatic(m) (m)
#define xTaskNotifyGive(t) ((void)(t))
#define xTaskGetTickCount() 0u
unsigned ulTaskNotifyTake(int clear, unsigned timeout);
void *xTaskCreateStatic(void (*fn)(void *), const char *, unsigned, void *, int, StackType_t *, StaticTask_t *);
