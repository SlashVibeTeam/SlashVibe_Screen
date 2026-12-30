#include "sv_streaming.h"
#include "udisp.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "driver/jpeg_decode.h"
#include "esp_log.h"
#include "esp_lv_adapter.h"
#include "esp_lv_adapter_display.h"
#include "esp_lv_adapter_ui.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "bsp/usb_device.h"
#include "display_lifecycle.h"
#include "fade_bench.h"
#include "usb_debug_image_runtime.h"
#include "usb_ota_session_runtime.h"

enum {
    FRAME_BUFFERS = 3,
    RGB_BYTES = SV_UDISP_WIDTH * SV_UDISP_HEIGHT * sizeof(uint16_t),
    DISPLAY_WAIT_MS = 250,
    COMMAND_WAIT_MS = 1000,
};

typedef struct {
    uint8_t *jpeg;
    size_t size;
    unsigned generation;
} jpeg_frame_t;

static const char *TAG = "streaming";
static lv_display_t *s_display;
static void (*s_cancel_input)(void);
static jpeg_decoder_handle_t s_decoder;
static jpeg_frame_t s_frames[FRAME_BUFFERS];
static QueueHandle_t s_free;
static QueueHandle_t s_complete;
static SemaphoreHandle_t s_receive_lock;
static TaskHandle_t s_worker;
static SemaphoreHandle_t s_decode_done;
/* The UI grants exactly one inactive panel canvas. The worker writes it until
 * it gives s_decode_done. Only the UI can publish it or return it to LVGL. */
static struct {
    jpeg_frame_t *frame;
    uint8_t *target;
    unsigned generation;
    bool decoded;
} s_job;
static bool s_decoding;
static atomic_bool s_bound;
static atomic_bool s_active;
static atomic_bool s_accepting;
static atomic_bool s_usb_session_reset;
static atomic_uint s_generation;
static atomic_uint s_received, s_decoded, s_busy_drops, s_decode_errors, s_submitted;

/* The Vendor callback owns assembly. Mode transitions reset it under the same lock. */
static jpeg_frame_t *s_receiving;
static size_t s_remaining;
/* The UI owner tracks the last frame handed to the panel. */
static uint64_t s_stream_fence;
static bool s_stream_submitted;
static _Atomic(const char *) s_enter_step = "idle";
static atomic_int s_enter_error;

static lv_timer_t *s_present_timer;

static void present_on_ui(lv_timer_t *timer);
static esp_err_t prepare_decoder(void);

static void return_frame(jpeg_frame_t *frame)
{
    configASSERT(frame);
    BaseType_t queued = xQueueSend(s_free, &frame, 0);
    configASSERT(queued == pdTRUE);
    (void)queued;
}

static bool reset_receive(void)
{
    if(xSemaphoreTake(s_receive_lock, pdMS_TO_TICKS(DISPLAY_WAIT_MS)) != pdTRUE) return false;
    if(s_receiving) {
        return_frame(s_receiving);
        s_receiving = NULL;
    }
    s_remaining = 0;
    jpeg_frame_t *frame;
    while(xQueueReceive(s_complete, &frame, 0) == pdTRUE) return_frame(frame);
    xSemaphoreGive(s_receive_lock);
    return true;
}

sv_streaming_stats_t sv_streaming_get_stats(void)
{
    return (sv_streaming_stats_t) {
        .received = atomic_load(&s_received),
        .decoded = atomic_load(&s_decoded),
        .submitted = atomic_load(&s_submitted),
        .busy_drops = atomic_load(&s_busy_drops),
        .decode_errors = atomic_load(&s_decode_errors),
        .last_enter_step = atomic_load(&s_enter_step),
        .last_enter_error = atomic_load(&s_enter_error),
    };
}

bool sv_streaming_is_active(void)
{
    return atomic_load(&s_active);
}

uint32_t sv_streaming_session(void)
{
    return atomic_load(&s_active) && !atomic_load(&s_usb_session_reset)
               ? atomic_load(&s_generation) : 0;
}

void sv_streaming_usb_session_reset(void)
{
    atomic_store(&s_usb_session_reset, true);
    atomic_store(&s_accepting, false);
}

void sv_streaming_receive(const uint8_t *data, size_t size)
{
    if(!size || !atomic_load(&s_accepting)) return;
    if(xSemaphoreTake(s_receive_lock, 0) != pdTRUE) return;
    if(!atomic_load(&s_accepting)) goto done;
    if(s_remaining == 0) {
        s_remaining = sv_udisp_jpeg_size(data, size);
        if(s_remaining == 0) goto done;
        if(xQueueReceive(s_free, &s_receiving, 0) == pdTRUE) {
            s_receiving->generation = atomic_load(&s_generation);
            s_receiving->size = 0;
        } else {
            atomic_fetch_add(&s_busy_drops, 1);
        }
        data += SV_UDISP_HEADER_SIZE;
        size -= SV_UDISP_HEADER_SIZE;
    }
    const size_t count = size < s_remaining ? size : s_remaining;
    if(s_receiving) {
        memcpy(s_receiving->jpeg + s_receiving->size, data, count);
        s_receiving->size += count;
    }
    s_remaining -= count;
    if(s_remaining == 0 && s_receiving) {
        atomic_fetch_add(&s_received, 1);
        if(xQueueSend(s_complete, &s_receiving, 0) != pdTRUE) return_frame(s_receiving);
        s_receiving = NULL;
    }
done:
    xSemaphoreGive(s_receive_lock);
}

static bool decode(const jpeg_frame_t *frame, uint8_t *target)
{
    const jpeg_decode_cfg_t cfg = {
        .output_format = JPEG_DECODE_OUT_FORMAT_RGB565,
        /* The IDF names the panel's little-endian RGB565 output BGR. */
        .rgb_order = JPEG_DEC_RGB_ELEMENT_ORDER_BGR,
        .conv_std = JPEG_YUV_RGB_CONV_STD_BT601,
    };
    jpeg_decode_picture_info_t info;
    uint32_t bytes = 0;
    return jpeg_decoder_get_info(frame->jpeg, frame->size, &info) == ESP_OK &&
           info.width == SV_UDISP_WIDTH && info.height == SV_UDISP_HEIGHT &&
           jpeg_decoder_process(s_decoder, &cfg, frame->jpeg, frame->size, target,
                                RGB_BYTES, &bytes) == ESP_OK && bytes == RGB_BYTES;
}

static void decode_job(void)
{
    s_job.decoded = false;
    if(atomic_load(&s_accepting) && s_job.generation == atomic_load(&s_generation)) {
        s_job.decoded = decode(s_job.frame, s_job.target);
        if(s_job.decoded) atomic_fetch_add(&s_decoded, 1);
        else atomic_fetch_add(&s_decode_errors, 1);
    }
    return_frame(s_job.frame);
    xSemaphoreGive(s_decode_done);
}

static void decode_task(void *context)
{
    (void)context;
    for(;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        decode_job();
    }
}

/* A timeout leaves the lease intact. The UI must keep dummy draw enabled
 * while JPEG DMA can still access this buffer. */
static bool wait_for_decoder(TickType_t ticks)
{
    if(s_decoding && xSemaphoreTake(s_decode_done, ticks) != pdTRUE) return false;
    s_decoding = false;
    return true;
}

static esp_err_t restore_monitor(void)
{
    if(!sv_streaming_is_active()) return ESP_OK;

    atomic_store(&s_accepting, false);
    if(!reset_receive()) return ESP_ERR_TIMEOUT;
    if(!wait_for_decoder(pdMS_TO_TICKS(DISPLAY_WAIT_MS))) return ESP_ERR_TIMEOUT;
    s_job.target = NULL;
    /* A submitted streaming buffer must finish scanning before LVGL may reuse it. */
    static uint64_t restore_fence;
    static bool restore_submitted;
    if(esp_lv_adapter_get_dummy_draw_enabled(s_display)) {
        if(s_stream_submitted) {
            esp_err_t drained = esp_lv_adapter_display_wait_presentation_after(
                s_display, s_stream_fence, DISPLAY_WAIT_MS);
            if(drained != ESP_OK) return drained;
            s_stream_submitted = false;
        }
        esp_err_t result = esp_lv_adapter_set_dummy_draw(s_display, false);
        if(result != ESP_OK) return result;
    }
    if(!restore_submitted) {
        esp_err_t result = esp_lv_adapter_display_capture_presentation_fence(s_display, &restore_fence);
        if(result != ESP_OK) return result;
        lv_obj_invalidate(lv_display_get_screen_active(s_display));
        lv_refr_now(s_display);
        restore_submitted = true;
    }
    esp_err_t result = esp_lv_adapter_display_wait_presentation_after(
        s_display, restore_fence, DISPLAY_WAIT_MS);
    if(result != ESP_OK) return result;

    restore_submitted = false;
    atomic_store(&s_active, false);
    ESP_LOGI(TAG, "Agent Monitor restored received=%u busy=%u bad_jpeg=%u submitted=%u",
             atomic_load(&s_received), atomic_load(&s_busy_drops),
             atomic_load(&s_decode_errors), atomic_load(&s_submitted));
    return ESP_OK;
}

static esp_err_t enter_result(const char *step, esp_err_t err)
{
    atomic_store(&s_enter_error, err);
    atomic_store(&s_enter_step, step);
    return err;
}

static esp_err_t set_mode_on_ui(const void *argument)
{
    if(!*(const bool *)argument) return restore_monitor();
    if(sv_streaming_is_active()) return atomic_load(&s_accepting) ? ESP_OK : ESP_ERR_NOT_FINISHED;

    atomic_store(&s_usb_session_reset, false);
    bsp_usb_device_status_t usb;
    bsp_usb_device_get_status(&usb);
    if(!usb.mounted || usb.suspended || display_lifecycle_phase() != DISPLAY_LIFECYCLE_PHASE_NORMAL ||
       usb_ota_session_runtime_is_active() || fade_bench_running() || usb_debug_image_runtime_is_visible() ||
       esp_lv_adapter_get_dummy_draw_enabled(s_display)) return enter_result("display_guard", ESP_ERR_INVALID_STATE);

    esp_err_t prepared = prepare_decoder();
    if(prepared != ESP_OK) return prepared;
    if(!s_present_timer) {
        s_present_timer = lv_timer_create(present_on_ui, 8, NULL);
        if(!s_present_timer) return enter_result("timer", ESP_ERR_NO_MEM);
    }
    esp_err_t result = esp_lv_adapter_set_dummy_draw(s_display, true);
    if(result != ESP_OK) return enter_result("display_owner", result);
    if(s_cancel_input) s_cancel_input();
    atomic_fetch_add(&s_generation, 1);
    atomic_store(&s_active, true);
    atomic_store(&s_accepting, true);
    if(atomic_load(&s_usb_session_reset)) {
        atomic_store(&s_accepting, false);
        (void)restore_monitor();
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGI(TAG, "Streaming ready");
    return enter_result("ready", ESP_OK);
}

esp_err_t sv_streaming_set_mode(bool streaming)
{
    if(!atomic_load(&s_bound)) return streaming ? ESP_ERR_INVALID_STATE : ESP_OK;
    return esp_lv_adapter_execute_ui(set_mode_on_ui, &streaming, sizeof(streaming), COMMAND_WAIT_MS, NULL);
}

static void present_on_ui(lv_timer_t *timer)
{
    (void)timer;
    if(!atomic_load(&s_bound)) return;
    if(atomic_load(&s_usb_session_reset) && sv_streaming_is_active()) {
        (void)restore_monitor();
    }
    if(!atomic_load(&s_accepting) || !wait_for_decoder(0)) return;

    if(s_job.target && s_job.decoded && s_job.generation == atomic_load(&s_generation)) {
        uint64_t fence;
        esp_err_t result = esp_lv_adapter_display_capture_presentation_fence(s_display, &fence);
        if(result == ESP_OK) result = esp_lv_adapter_dummy_draw_flush_buf(s_display, s_job.target);
        /* The V6 bridge has not submitted this buffer while waiting for a free successor. */
        if(result == ESP_ERR_NOT_FINISHED) return;
        if(result == ESP_OK) {
            s_stream_fence = fence;
            s_stream_submitted = true;
            atomic_fetch_add(&s_submitted, 1);
        } else {
            ESP_LOGW(TAG, "Display submission: %s", esp_err_to_name(result));
        }
    }
    s_job.target = NULL;
    if(!uxQueueMessagesWaiting(s_complete)) return;
    uint8_t *target = esp_lv_adapter_dummy_draw_get_free_buf(s_display);
    if(!target) return;

    jpeg_frame_t *frame, *newer;
    if(xQueueReceive(s_complete, &frame, 0) != pdTRUE) return;
    for(unsigned i = 1; i < FRAME_BUFFERS && xQueueReceive(s_complete, &newer, 0) == pdTRUE; ++i) {
        return_frame(frame);
        frame = newer;
    }
    s_job.frame = frame;
    s_job.target = target;
    s_job.generation = frame->generation;
    s_decoding = true;
    xTaskNotifyGive(s_worker);
}

static esp_err_t prepare_decoder(void)
{
    if(s_worker) return ESP_OK;
    const jpeg_decode_memory_alloc_cfg_t input = {.buffer_direction = JPEG_DEC_ALLOC_INPUT_BUFFER};
    const jpeg_decode_engine_cfg_t engine = {.timeout_ms = 50};
    s_free = xQueueCreate(FRAME_BUFFERS, sizeof(jpeg_frame_t *));
    s_complete = xQueueCreate(FRAME_BUFFERS, sizeof(jpeg_frame_t *));
    s_receive_lock = xSemaphoreCreateMutex();
    s_decode_done = xSemaphoreCreateBinary();
    esp_err_t result = ESP_ERR_NO_MEM;
    const char *step = "queues";
    if(!s_free || !s_complete || !s_receive_lock || !s_decode_done) goto failed;
    step = "jpeg_buffer";
    for(unsigned i = 0; i < FRAME_BUFFERS; ++i) {
        size_t capacity;
        s_frames[i].jpeg = jpeg_alloc_decoder_mem(SV_UDISP_MAX_JPEG, &input, &capacity);
        if(!s_frames[i].jpeg) goto failed;
        return_frame(&s_frames[i]);
    }
    step = "jpeg_engine";
    result = jpeg_new_decoder_engine(&engine, &s_decoder);
    if(result != ESP_OK) goto failed;
    step = "jpeg_worker";
    if(xTaskCreatePinnedToCore(decode_task, "streaming_jpeg", 4096, NULL, 5, &s_worker, 1) != pdPASS) {
        result = ESP_ERR_NO_MEM;
        goto failed;
    }
    return ESP_OK;

failed:
    if(s_decoder) {
        jpeg_del_decoder_engine(s_decoder);
        s_decoder = NULL;
    }
    for(unsigned i = 0; i < FRAME_BUFFERS; ++i) {
        free(s_frames[i].jpeg);
        s_frames[i].jpeg = NULL;
    }
    if(s_decode_done) vSemaphoreDelete(s_decode_done);
    if(s_receive_lock) vSemaphoreDelete(s_receive_lock);
    if(s_complete) vQueueDelete(s_complete);
    if(s_free) vQueueDelete(s_free);
    return enter_result(step, result);
}

esp_err_t sv_streaming_start(lv_display_t *display, void (*cancel_input)(void))
{
    if(!display) return ESP_ERR_INVALID_ARG;
    s_display = display;
    s_cancel_input = cancel_input;
    atomic_store(&s_bound, true);
    return ESP_OK;
}
