#pragma once

#include <stddef.h>
#include <stdint.h>

typedef int esp_err_t;
enum {
    ESP_OK = 0,
    ESP_FAIL = -1,
    ESP_ERR_INVALID_ARG = 0x102,
    ESP_ERR_INVALID_STATE = 0x103,
    ESP_ERR_INVALID_SIZE = 0x104,
    ESP_ERR_NOT_SUPPORTED = 0x106,
    ESP_ERR_TIMEOUT = 0x107,
};
typedef unsigned portMUX_TYPE;
typedef uint32_t TickType_t;
static inline const char *esp_err_to_name(esp_err_t error)
{
    (void)error;
    return "host error";
}
#define portMUX_INITIALIZER_UNLOCKED 0
#define pdMS_TO_TICKS(ms) (ms)

void recovery_test_enter(portMUX_TYPE *mux);
void recovery_test_leave(portMUX_TYPE *mux);
void recovery_test_log(const char *tag, const char *format, ...);
TickType_t xTaskGetTickCount(void);
void esp_restart(void);
#define taskENTER_CRITICAL(mux) recovery_test_enter(mux)
#define taskEXIT_CRITICAL(mux) recovery_test_leave(mux)
#define ESP_LOGW recovery_test_log
#define ESP_RETURN_ON_ERROR(expr, tag, ...) do { \
    const esp_err_t result = (expr); \
    if(result != ESP_OK) return result; \
} while(0)
