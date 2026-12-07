#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef int esp_err_t;
enum { ESP_OK, ESP_ERR_NO_MEM, ESP_ERR_INVALID_STATE, ESP_ERR_INVALID_ARG,
       ESP_ERR_INVALID_SIZE, ESP_ERR_INVALID_CRC, ESP_ERR_NOT_SUPPORTED, ESP_ERR_TIMEOUT, ESP_FAIL };
const char *esp_err_to_name(esp_err_t error);
#define CONFIG_SLASHVIBE_BOARD_PROFILE_NAME "real_v6_boe_3_97_no_small"
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef uint32_t TickType_t;
typedef void *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);
typedef unsigned portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define pdTRUE 1
#define pdPASS 1
#define pdMS_TO_TICKS(ms) (ms)
void test_enter(portMUX_TYPE *mux);
void test_leave(portMUX_TYPE *mux);
void test_log(const char *tag, const char *format, ...);
#define taskENTER_CRITICAL test_enter
#define taskEXIT_CRITICAL test_leave
#define ESP_LOGI test_log
#define ESP_LOGW test_log
uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait);
BaseType_t xTaskNotifyGive(TaskHandle_t task);
void vTaskDelay(TickType_t ticks);
BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stack,
                                   void *arg, UBaseType_t priority, TaskHandle_t *handle, BaseType_t core);

void tud_cdc_rx_cb(uint8_t interface_number);
void tud_cdc_line_state_cb(uint8_t interface_number, bool dtr, bool rts);
uint32_t tud_cdc_n_available(uint8_t interface_number);
uint32_t tud_cdc_n_read(uint8_t interface_number, void *buffer, uint32_t capacity);
void tud_cdc_n_read_flush(uint8_t interface_number);
uint32_t sv_tud_cdc_read_if(uint8_t interface_number, void *buffer, uint32_t capacity,
                            bool (*accept)(void *), void *context);
