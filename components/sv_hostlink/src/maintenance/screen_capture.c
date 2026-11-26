#include "sv_hostlink_capture.h"
#include "bsp/usb_device.h"
#include "usb_cdc_runtime.h"
#include "hostlink/maintenance_frame.h"
#include "hostlink/usb_frame_tx.h"
#include "slashvibe_hostlink_protocol.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum {
    SCREENSHOT_FRAME_BEGIN = 0x88, SCREENSHOT_FRAME_DATA = 0x89, SCREENSHOT_FRAME_END = 0x8a,
    SCREENSHOT_FORMAT_RGB565_LE = 1, SCREENSHOT_METADATA_SIZE = 24,
    SCREENSHOT_CHUNK_SIZE = 512, SCREENSHOT_MAX_BYTES = 4 * 1024 * 1024,
    SCREENSHOT_TX_TIMEOUT_MS = 3000, SCREENSHOT_TRANSFER_TIMEOUT_MS = 10000,
    SCREENSHOT_TASK_STACK_SIZE = 4096,
};
static const char *TAG = "host_capture";
static sv_hostlink_capture_provider_t s_provider;
static atomic_bool s_configured, s_capture_busy;
static atomic_uint s_capture_id;
static TaskHandle_t s_capture_task;
static StaticTask_t s_capture_task_state;
static EXT_RAM_BSS_ATTR StackType_t s_capture_task_stack[SCREENSHOT_TASK_STACK_SIZE / sizeof(StackType_t)];
/* During busy periods, CDC does not override requests; notify it to be handled by the unique screenshot worker. */
static uint32_t s_request_generation;
static uint16_t s_request_seq;

esp_err_t sv_hostlink_capture_configure(const sv_hostlink_capture_provider_t *provider)
{
    if(!provider || !provider->take || !provider->release) return ESP_ERR_INVALID_ARG;
    if(atomic_load_explicit(&s_configured, memory_order_acquire))
        return s_provider.take == provider->take && s_provider.release == provider->release ? ESP_OK : ESP_ERR_INVALID_STATE;
    s_provider = *provider;
    atomic_store_explicit(&s_configured, true, memory_order_release);
    return ESP_OK;
}
static esp_err_t reply(uint32_t generation, const uint8_t *body, size_t size, uint32_t timeout)
{
    esp_err_t result = sv_usb_frame_write(SV_USB_MAINTENANCE, body, size, generation, timeout);
    if(result != ESP_OK) ESP_LOGW(TAG, "screenshot reply failed: %s", esp_err_to_name(result));
    return result;
}

static void error(uint32_t generation, const usb_ota_bin_frame_t *request, esp_err_t code)
{
    uint8_t body[64];
    size_t size = sv_maintenance_error(body, sizeof(body), request, code, "capture failed");
    (void)reply(generation, body, size, 100);
}

static esp_err_t write_capture(uint32_t generation, int64_t deadline, const uint8_t *body, size_t size)
{
    int64_t remaining = deadline - esp_timer_get_time();
    if(remaining < 2000) return ESP_ERR_TIMEOUT;
    uint32_t timeout = (uint32_t)(remaining / 2000); /* lock acquisition plus write */
    if(timeout > SCREENSHOT_TX_TIMEOUT_MS) timeout = SCREENSHOT_TX_TIMEOUT_MS;
    return reply(generation, body, size, timeout);
}
static void capture_once(uint32_t capture_id)
{
    const uint32_t generation = s_request_generation;
    usb_ota_bin_frame_t request = {.type=0x30,.seq=s_request_seq};
    uint32_t image_crc = 0;
    sv_hostlink_capture_frame_t frame = {0};
    bool acquired = false;
    esp_err_t result = generation == usb_cdc_runtime_connection_generation() ? s_provider.take(&frame) : ESP_ERR_INVALID_STATE;
    if(result != ESP_OK) goto done;
    acquired = true;
    if(!frame.pixels || frame.bytes_per_pixel != 2 || frame.size == 0 || frame.size > SCREENSHOT_MAX_BYTES ||
       frame.size != (uint64_t)frame.physical_width * frame.physical_height * 2U) {
        result = ESP_ERR_INVALID_SIZE;
        goto done;
    }
    if(generation != usb_cdc_runtime_connection_generation()) { result = ESP_ERR_INVALID_STATE; goto done; }
    int64_t deadline = esp_timer_get_time() + (int64_t)SCREENSHOT_TRANSFER_TIMEOUT_MS * 1000;
    image_crc = slashvibe_hostlink_crc32_reflected(frame.pixels, frame.size);
    uint8_t body[8 + SCREENSHOT_CHUNK_SIZE];
    sv_maintenance_header(body, SCREENSHOT_FRAME_BEGIN, &request);
    uint8_t *metadata = body + 4;
    slashvibe_hostlink_write_le32(metadata, capture_id);
    slashvibe_hostlink_write_le16(metadata + 4, frame.physical_width);
    slashvibe_hostlink_write_le16(metadata + 6, frame.physical_height);
    slashvibe_hostlink_write_le16(metadata + 8, frame.logical_width);
    slashvibe_hostlink_write_le16(metadata + 10, frame.logical_height);
    slashvibe_hostlink_write_le16(metadata + 12, frame.rotation);
    metadata[14] = frame.bytes_per_pixel;
    metadata[15] = SCREENSHOT_FORMAT_RGB565_LE;
    slashvibe_hostlink_write_le32(metadata + 16, frame.size);
    slashvibe_hostlink_write_le32(metadata + 20, image_crc);
    result = write_capture(generation, deadline, body, 4 + SCREENSHOT_METADATA_SIZE);
    sv_maintenance_header(body, SCREENSHOT_FRAME_DATA, &request);
    for(size_t offset = 0; result == ESP_OK && offset < frame.size; offset += SCREENSHOT_CHUNK_SIZE) {
        size_t n = frame.size - offset;
        if(n > SCREENSHOT_CHUNK_SIZE) n = SCREENSHOT_CHUNK_SIZE;
        slashvibe_hostlink_write_le32(body+4, offset);
        memcpy(body+8, frame.pixels+offset, n);
        result = write_capture(generation, deadline, body, 8+n);
    }
done:
    if(acquired) {
        esp_err_t released = s_provider.release(&frame);
        if(released != ESP_OK) { ESP_LOGE(TAG, "frame release failed: %s", esp_err_to_name(released)); result = released; }
    }
    if(result == ESP_OK) {
        uint8_t end[8];
        sv_maintenance_header(end, SCREENSHOT_FRAME_END, &request);
        slashvibe_hostlink_write_le32(end+4, image_crc);
        (void)write_capture(generation, deadline, end, sizeof(end));
    } else error(generation, &request, result);
}
static void capture_task(void *unused)
{
    (void)unused;
    for(;;) {
        uint32_t id = ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if(!id) continue;
        capture_once(id);
        atomic_store_explicit(&s_capture_busy, false, memory_order_release);
    }
}
void sv_hostlink_capture_request(uint8_t type, uint16_t seq, uint32_t generation)
{
    usb_ota_bin_frame_t request = {.type=type,.seq=seq};
    uint8_t accepted[10];
    if(type == 0x33) {
        uint8_t status[5];
        sv_maintenance_header(status, 0x8b, &request);
        status[4] = atomic_load_explicit(&s_capture_busy, memory_order_acquire);
        (void)reply(generation,status,sizeof(status),100);
        return;
    }
    if(!atomic_load_explicit(&s_configured, memory_order_acquire)) {
        error(generation,&request,ESP_ERR_INVALID_STATE);
        return;
    }
    bool expected = false;
    if(!atomic_compare_exchange_strong_explicit(&s_capture_busy, &expected, true, memory_order_acq_rel, memory_order_acquire)) {
        error(generation,&request,ESP_ERR_NOT_FINISHED);
        return;
    }
    uint32_t id = atomic_fetch_add_explicit(&s_capture_id, 1U, memory_order_relaxed) + 1U;
    if(!id) id = atomic_fetch_add_explicit(&s_capture_id, 1U, memory_order_relaxed) + 1U;
    if(!s_capture_task) s_capture_task = xTaskCreateStatic(capture_task, "screen_capture", SCREENSHOT_TASK_STACK_SIZE,
        NULL, 4, s_capture_task_stack, &s_capture_task_state);
    if(!s_capture_task) {
        error(generation,&request,ESP_ERR_NO_MEM);
        atomic_store_explicit(&s_capture_busy, false, memory_order_release);
        return;
    }
    s_request_generation = generation;
    s_request_seq = seq;
    if(reply(generation, accepted, sv_maintenance_ack(accepted, &request, id, 0), 100) != ESP_OK) {
        atomic_store_explicit(&s_capture_busy, false, memory_order_release);
        return;
    }
    if(xTaskNotify(s_capture_task, id, eSetValueWithOverwrite) != pdPASS) {
        error(generation,&request,ESP_FAIL);
        atomic_store_explicit(&s_capture_busy, false, memory_order_release);
    }
    return;
}
