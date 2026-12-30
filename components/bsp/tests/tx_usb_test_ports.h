#pragma once

#include "esp_err.h"
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE 1
#define CONFIG_SLASHVIBE_TX_USB_AC710_COMPAT 1
#define CONFIG_SLASHVIBE_TX_USB_GPIO26_27_CONFIRMED 1
#define CONFIG_SLASHVIBE_TX_USB_VBUS_STABLE_MS 50
#define CONFIG_SLASHVIBE_TX_USB_PING_TIMEOUT_MS 300
#define CONFIG_SLASHVIBE_TX_USB_HEARTBEAT_MS 1000
#define CONFIG_SLASHVIBE_TX_USB_VID 0x3654
#define CONFIG_SLASHVIBE_TX_USB_PID 0x4655
#define CONFIG_SLASHVIBE_TX_USB_CDC_INTERFACE 0
#define ESP_ERR_NOT_FINISHED 0x109
#define ESP_ERR_NOT_SUPPORTED 0x106
#define ESP_INTR_FLAG_LEVEL1 1
#define BIT1 2
#define EXT_RAM_BSS_ATTR
#define ESP_LOGI(tag, ...) do { (void)(tag); if (0) printf(__VA_ARGS__); } while (0)
#define ESP_LOGW ESP_LOGI
#define heap_caps_get_free_size(cap) 0
#define heap_caps_get_largest_free_block(cap) 0
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(lock) assert((*(lock))++ == 0)
#define portEXIT_CRITICAL(lock) assert(--(*(lock)) == 0)
#define pdTRUE 1
#define pdPASS 1
#define pdMS_TO_TICKS(ms) (ms)
static unsigned s_notifications;
#define xTaskNotifyGive(handle) ((void)(handle), ++s_notifications)
#define xTaskCreate(fn, name, stack, arg, pri, handle) ((void)(fn), pdPASS)
#define xTaskCreateStatic(fn, name, size, arg, pri, stack, task) ((void)(stack), (task))
#define vTaskDelete(handle) ((void)(handle))
static void vTaskDelay(unsigned ticks);
#define ulTaskNotifyTake(clear, ticks) worker_wait(ticks)

typedef unsigned portMUX_TYPE, StackType_t, StaticTask_t;
typedef void *TaskHandle_t, *usb_device_handle_t, *cdc_acm_dev_hdl_t;

typedef struct {
    uint8_t *data;
    size_t size;
    bool pending;
} StaticQueue_t, *QueueHandle_t;

static QueueHandle_t xQueueCreateStatic(size_t count, size_t size, uint8_t *data, QueueHandle_t q)
{
    assert(count);
    *q = (StaticQueue_t){.data = data, .size = size};
    return q;
}

static bool xQueueSend(QueueHandle_t q, const void *item, unsigned wait)
{
    assert(!wait && !q->pending);
    memcpy(q->data, item, q->size);
    q->pending = true;
    return true;
}

static bool xQueueReceive(QueueHandle_t q, void *item, unsigned wait)
{
    assert(!wait);
    if (!q->pending) return false;
    memcpy(item, q->data, q->size);
    q->pending = false;
    return true;
}

typedef struct {
    uint8_t *data;
    size_t used, capacity;
} StaticStreamBuffer_t, *StreamBufferHandle_t;
#define xStreamBufferCreateStatic(n, step, buf, stream) \
    ((*(stream) = (StaticStreamBuffer_t){.data = (buf), .capacity = (n)}), (stream))
#define xStreamBufferReset(stream) ((stream)->used = 0)
static size_t xStreamBufferSend(StreamBufferHandle_t stream, const void *p, size_t n, unsigned wait)
{
    assert(!wait && n + stream->used <= stream->capacity);
    memcpy(stream->data + stream->used, p, n);
    stream->used += n;
    return n;
}

static size_t xStreamBufferReceive(StreamBufferHandle_t stream, void *p, size_t n, unsigned wait)
{
    const size_t used = stream->used < n ? stream->used : n;
    assert(!wait);
    memcpy(p, stream->data, used);
    stream->used -= used;
    memmove(stream->data, stream->data + used, stream->used);
    return used;
}

enum { CDC_ACM_HOST_ERROR, CDC_ACM_HOST_TRANSFER_SUBMIT_ERROR, CDC_ACM_HOST_DEVICE_DISCONNECTED };
enum { USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS = 1, USB_HOST_LIB_EVENT_FLAGS_ALL_FREE = 2 };
typedef enum { USB_SPEED_LOW, USB_SPEED_FULL, USB_SPEED_HIGH } usb_speed_t;
typedef struct { unsigned num_devices; } usb_host_lib_info_t;
typedef struct { unsigned dev_addr, speed; } usb_device_info_t;
typedef struct { unsigned idVendor, idProduct, bDeviceClass, bDeviceSubClass, bDeviceProtocol; } usb_device_desc_t;
typedef struct { unsigned wTotalLength, bNumInterfaces; } usb_config_desc_t;
typedef struct { unsigned skip_phy_setup, root_port_unpowered, intr_flags, peripheral_map; } usb_host_config_t;
typedef struct { unsigned type; struct { int error; } data; } cdc_acm_host_dev_event_data_t;
typedef struct {
    unsigned driver_task_stack_size, driver_task_priority, xCoreID;
    void (*new_dev_cb)(usb_device_handle_t);
} cdc_acm_host_driver_config_t;
typedef struct {
    unsigned connection_timeout_ms, out_buffer_size, in_buffer_size;
    void (*event_cb)(const cdc_acm_host_dev_event_data_t *, void *);
    bool (*data_cb)(const uint8_t *, size_t, void *);
    void *user_arg;
} cdc_acm_host_device_config_t;
typedef struct {
    esp_err_t result;
    unsigned attempt, stage, elapsed_ms, device_count, matched_address, config_length;
} cdc_acm_host_open_diagnostics_t;
static unsigned s_host_devices;
#define usb_host_lib_info(info) ((info)->num_devices = s_host_devices, ESP_OK)
#define usb_host_lib_handle_events(ticks, flags) ESP_OK
#define usb_host_device_free_all() ESP_OK
#define usb_host_device_info(dev, info) ((void)(dev), ESP_ERR_INVALID_STATE)
#define usb_host_get_device_descriptor(dev, desc) ESP_ERR_INVALID_STATE
#define usb_host_get_active_config_descriptor(dev, desc) ESP_ERR_INVALID_STATE
#define usb_host_install(cfg) ((void)(cfg), ESP_OK)
#define usb_host_uninstall() ESP_OK
#define cdc_acm_host_install(cfg) ((void)(cfg), ESP_OK)
#define cdc_acm_host_uninstall() ESP_OK
#define cdc_acm_host_notify_lib_events_processed() ((void)0)
#define cdc_acm_host_get_open_diagnostics(out) ESP_OK
#define cdc_acm_host_open_stage_name(stage) ((void)(stage), "host")
#define cdc_acm_host_set_control_line_state(dev, dtr, rts) ESP_OK
#define CDC_HOST_ANY_PID 0
#define cdc_acm_host_open(vid, pid, itf, cfg, out) ((void)(pid), (void)(cfg), open_device(out))
#define cdc_acm_host_close(dev) close_device(dev)
#define cdc_acm_host_data_tx_blocking(dev, wire, n, ms) write_device(dev, wire, n, ms)

static int64_t esp_timer_get_time(void);
static void worker_wait(unsigned ticks);
static esp_err_t open_device(cdc_acm_dev_hdl_t *out);
static esp_err_t close_device(cdc_acm_dev_hdl_t device);
static esp_err_t write_device(cdc_acm_dev_hdl_t device, const uint8_t *wire, size_t n, uint32_t ms);
