#include "sv_debug_usb.h"
#include "sv_debug_restart.h"
#include "bsp/display.h"
#include "usb_device_diag.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>

static void usb_debug_basic_restart_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(500));
    const esp_err_t blank_result = bsp_display_prepare_restart();
    if(blank_result != ESP_OK) {
        usb_device_diag_local("RESTART display blank failed (%s)",
                               esp_err_to_name(blank_result));
    }
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_restart();
}

#define USB_DEBUG_RESTART_TASK_STACK_BYTES 2048U

static StaticTask_t s_usb_debug_restart_task_state;
static StackType_t s_usb_debug_restart_task_stack[
    USB_DEBUG_RESTART_TASK_STACK_BYTES / sizeof(StackType_t)];
static atomic_bool s_usb_debug_restart_pending;

void sv_debug_restart_request(void *user_ctx)
{
    (void)user_ctx;
    bool expected = false;
    /* Reserve the static TCB and stack before task creation can yield. */
    if(!atomic_compare_exchange_strong(&s_usb_debug_restart_pending,
                                       &expected, true)) {
        return;
    }
    TaskHandle_t task = xTaskCreateStatic(usb_debug_basic_restart_task,
                                          "usb_dbg_restart",
                                          USB_DEBUG_RESTART_TASK_STACK_BYTES,
                                          NULL,
                                          8,
                                          s_usb_debug_restart_task_stack,
                                          &s_usb_debug_restart_task_state);
    if(task == NULL) {
        atomic_store(&s_usb_debug_restart_pending, false);
        sv_debug_usb_reply("SVDBG:RESTART ERROR task unavailable");
    }
}
