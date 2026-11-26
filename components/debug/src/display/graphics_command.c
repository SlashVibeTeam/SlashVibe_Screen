#include "sv_debug_usb.h"
#include "sv_debug_graphics.h"
#include "usb_cdc_runtime.h"
#include "esp_lv_adapter_ui.h"
#include "slashvibe_debug_command_output.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <string.h>

typedef struct {
    uint32_t generation;
    sv_debug_graphics_handler_t callback;
    char command[2304];
} graphics_request_t;
_Static_assert(sizeof(graphics_request_t) <= ESP_LV_ADAPTER_UI_ARGUMENT_MAX, "UI command copy capacity");
/* CDC The unique caller reserves a result slot, and the UI only writes the result, without sending it. It will not be reused until the callback exits after a timeout.
 * Fade has a maximum buffer size of 1088 bytes; Aurora can output up to one status and one error. */
static struct { char lines[2][1088]; unsigned count; bool overflow; } s_graphics_reply;
static bool s_graphics_pending;
static atomic_bool s_graphics_done;
static bool graphics_request_current(const graphics_request_t *request)
{
    return request->generation == usb_cdc_runtime_connection_generation();
}
static void graphics_send(const char *line, void *context)
{
    const graphics_request_t *request = context;
    const int64_t deadline = esp_timer_get_time() + 100000;
    esp_err_t result;
    do {
        result = sv_debug_usb_reply_bound(line, request->generation, 0);
        if(result != ESP_ERR_NOT_FINISHED) break;
        if(esp_timer_get_time() >= deadline) { result = ESP_ERR_TIMEOUT; break; }
        vTaskDelay(1);
    } while(true);
    if(result != ESP_OK) ESP_LOGW("ui_command", "reply unavailable: %s", esp_err_to_name(result));
}
static void graphics_emit(const char *line, void *context)
{
    (void)context;
    size_t length = strlen(line);
    if(s_graphics_reply.count == 2 || length >= sizeof(s_graphics_reply.lines[0])) {
        s_graphics_reply.overflow = true;
        return;
    }
    memcpy(s_graphics_reply.lines[s_graphics_reply.count++], line, length + 1);
}
static esp_err_t graphics_process_on_ui(const void *data)
{
    const graphics_request_t *request = data;
    esp_err_t result = graphics_request_current(request) ?
        request->callback(request->command, graphics_emit, NULL) : ESP_ERR_INVALID_STATE;
    atomic_store_explicit(&s_graphics_done, true, memory_order_release);
    return result;
}
esp_err_t sv_debug_graphics_execute(const char *module, sv_debug_graphics_handler_t callback, const char *command)
{
    graphics_request_t request = {.generation = usb_cdc_runtime_connection_generation(), .callback = callback};
    const slashvibe_debug_command_io_t io = {.emit = graphics_send};
    if(s_graphics_pending && !atomic_load_explicit(&s_graphics_done, memory_order_acquire)) {
        slashvibe_debug_command_emit_module_result(module, ESP_ERR_NOT_FINISHED, &io, &request);
        return ESP_ERR_NOT_FINISHED;
    }
    s_graphics_pending = false;
    esp_lv_adapter_ui_result_t outcome = {0};
    esp_err_t result = ESP_ERR_INVALID_ARG;
    size_t length = strlen(command);
    if(length < sizeof(request.command)) {
        memcpy(request.command, command, length + 1U);
        s_graphics_reply.count = 0;
        s_graphics_reply.overflow = false;
        atomic_store_explicit(&s_graphics_done, false, memory_order_release);
        result = esp_lv_adapter_execute_ui(graphics_process_on_ui, &request, sizeof(request), 1000U, &outcome);
        s_graphics_pending = outcome.pending;
    }
    if(!outcome.started || outcome.pending) {
        slashvibe_debug_command_emit_module_result(module, result, &io, &request);
    } else if(s_graphics_reply.overflow) {
        graphics_send("SVDBG:ERR diagnostic line overflow", &request);
        return ESP_ERR_INVALID_SIZE;
    } else {
        for(unsigned i = 0; i < s_graphics_reply.count; ++i)
            graphics_send(s_graphics_reply.lines[i], &request);
    }
    return result;
}
