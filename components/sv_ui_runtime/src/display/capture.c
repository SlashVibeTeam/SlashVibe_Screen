#include "sv_ui_capture.h"
#include "esp_heap_caps.h"
#include "esp_lv_adapter.h"
#include "esp_lv_adapter_ui.h"
#include "freertos/FreeRTOS.h"
#include <string.h>

enum { CAPTURE_WAIT_MS = 6000, CAPTURE_MAX_BYTES = 4 * 1024 * 1024 };
typedef enum { EMPTY, CAPTURING, READY, HELD, ABANDONED, RELEASING } capture_phase_t;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static capture_phase_t s_phase;
static uint32_t s_sequence;
static sv_ui_capture_frame_t s_frame;

static esp_err_t capture_on_ui(const void *unused)
{
    (void)unused;
    lv_display_t *display = lv_display_get_default();
    esp_lv_adapter_frame_snapshot_info_t info = {0};
    uint8_t *pixels = NULL;
    esp_err_t result = display ? esp_lv_adapter_get_frame_snapshot_info(display, &info) : ESP_ERR_INVALID_STATE;
    if(result == ESP_OK && (info.bytes_per_pixel != 2 || info.data_size == 0 ||
       info.data_size > CAPTURE_MAX_BYTES || info.data_size != (uint64_t)info.physical_width * info.physical_height * 2U))
        result = ESP_ERR_NOT_SUPPORTED;
    if(result == ESP_OK) {
        pixels = heap_caps_malloc(info.data_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if(!pixels) result = ESP_ERR_NO_MEM;
    }
    if(result == ESP_OK) result = esp_lv_adapter_copy_frame_snapshot(display, pixels, info.data_size, &info);
    if(result != ESP_OK && pixels) { heap_caps_free(pixels); pixels = NULL; }
    taskENTER_CRITICAL(&s_lock);
    if(s_phase == ABANDONED) {
        taskEXIT_CRITICAL(&s_lock);
        if(pixels) heap_caps_free(pixels);
        taskENTER_CRITICAL(&s_lock);
        s_phase = EMPTY;
        taskEXIT_CRITICAL(&s_lock);
        return result;
    }
    s_frame = (sv_ui_capture_frame_t){.lease = s_sequence, .pixels = pixels, .size = info.data_size,
        .physical_width = info.physical_width, .physical_height = info.physical_height,
        .logical_width = info.logical_width, .logical_height = info.logical_height,
        .rotation = (uint16_t)info.rotation, .bytes_per_pixel = info.bytes_per_pixel};
    s_phase = READY;
    taskEXIT_CRITICAL(&s_lock);
    return result;
}

esp_err_t sv_ui_capture_take(sv_ui_capture_frame_t *frame)
{
    if(!frame) return ESP_ERR_INVALID_ARG;
    memset(frame, 0, sizeof(*frame));
    taskENTER_CRITICAL(&s_lock);
    if(s_phase != EMPTY) { taskEXIT_CRITICAL(&s_lock); return ESP_ERR_NOT_FINISHED; }
    if(++s_sequence == 0) ++s_sequence;
    s_frame = (sv_ui_capture_frame_t){0};
    s_phase = CAPTURING;
    taskEXIT_CRITICAL(&s_lock);
    esp_lv_adapter_ui_result_t outcome = {0};
    esp_err_t result = esp_lv_adapter_execute_ui(capture_on_ui, NULL, 0, CAPTURE_WAIT_MS, &outcome);
    taskENTER_CRITICAL(&s_lock);
    if(result == ESP_OK && s_phase == READY && s_frame.pixels) {
        *frame = s_frame;
        s_phase = HELD;
        taskEXIT_CRITICAL(&s_lock);
        return ESP_OK;
    }
    if(outcome.pending && s_phase == CAPTURING) {
        s_phase = ABANDONED;
        taskEXIT_CRITICAL(&s_lock);
        return result;
    }
    /* The callback has just been completed, but the wait timer has timed out: The component will still reclaim it, and will not hand over the delayed frame. */
    const uint8_t *pixels = s_frame.pixels;
    s_phase = RELEASING;
    taskEXIT_CRITICAL(&s_lock);
    if(pixels) heap_caps_free((void *)pixels);
    taskENTER_CRITICAL(&s_lock);
    s_frame = (sv_ui_capture_frame_t){0};
    s_phase = EMPTY;
    taskEXIT_CRITICAL(&s_lock);
    return result == ESP_OK ? ESP_ERR_INVALID_STATE : result;
}

esp_err_t sv_ui_capture_release(const sv_ui_capture_frame_t *frame)
{
    if(!frame) return ESP_ERR_INVALID_ARG;
    taskENTER_CRITICAL(&s_lock);
    if(s_phase != HELD || !frame->pixels || frame->pixels != s_frame.pixels || frame->lease != s_frame.lease) {
        taskEXIT_CRITICAL(&s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t *pixels = s_frame.pixels;
    s_phase = RELEASING;
    taskEXIT_CRITICAL(&s_lock);
    heap_caps_free((void *)pixels);
    taskENTER_CRITICAL(&s_lock);
    s_frame = (sv_ui_capture_frame_t){0};
    s_phase = EMPTY;
    taskEXIT_CRITICAL(&s_lock);
    return ESP_OK;
}
