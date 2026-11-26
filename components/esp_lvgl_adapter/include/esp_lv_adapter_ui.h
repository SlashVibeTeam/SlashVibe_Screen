#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif

#define ESP_LV_ADAPTER_UI_ARGUMENT_MAX 2320U
typedef esp_err_t (*esp_lv_adapter_ui_callback_t)(const void *arguments);
typedef struct { bool started; bool pending; } esp_lv_adapter_ui_result_t;
/* Only within the unique LVGL worker, with the original display lock retained. The parameter section is copied to the fixed slot; the callback is read-only.
 * The return value for the slot is NOT_FINISHED, the return value for not started/paused is INVALID_STATE, and a refusal results in an infinite/zero wait.
 * Queue oversights will be canceled; started callbacks cannot be interrupted. If a timeout occurs, the result will be set to TIMEOUT, and outcome->pending=true.
 * The pointers in the parameters must point to objects that are still valid at the time of completion. Resources are reserved by the calling module during the pending phase.
 * Do not release after a timeout. The next task must wait for the previous one to exit. Should not be called from an ISR or other tasks with a display lock.
 * Pausing will cancel any work that has not been executed. Callback functions cannot wait for UI timers or manage the lifecycle of reentrant adapters.
 * The init/start/deinit functions are still managed serially by the platform owner. The calls within the UI worker are executed directly without queuing. */
esp_err_t esp_lv_adapter_execute_ui(esp_lv_adapter_ui_callback_t callback,
                                    const void *arguments, size_t argument_size,
                                    uint32_t timeout_ms, esp_lv_adapter_ui_result_t *outcome);
#ifdef __cplusplus
}
#endif
