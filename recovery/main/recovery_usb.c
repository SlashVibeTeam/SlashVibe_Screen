#include "bsp/usb_device.h"
#include "recovery_usb.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "recovery_protocol.h"

enum {
    RECOVERY_RX_CHUNK = 512,
    RECOVERY_RX_BUDGET = 4096,
    RECOVERY_RX_CAPACITY = 8192,
};

static const char *TAG = "sv_recovery_usb";
static portMUX_TYPE s_rx_mux = portMUX_INITIALIZER_UNLOCKED;
static atomic_uint s_generation;
static uint8_t s_rx_bytes[RECOVERY_RX_CAPACITY];
static size_t s_head;
static size_t s_used;
static uint32_t s_protocol_generation;  /* Only accessible through the Recovery main task. */

uint32_t slashvibe_recovery_usb_generation(void)
{
    return atomic_load_explicit(&s_generation, memory_order_acquire);
}

static uint32_t reset_rx_locked(void)
{
    s_head = 0;
    s_used = 0;
    return atomic_fetch_add_explicit(&s_generation, 1U, memory_order_release) + 1U;
}

static void recovery_rx_reset(void)
{
    taskENTER_CRITICAL(&s_rx_mux);
    (void)reset_rx_locked();
    taskEXIT_CRITICAL(&s_rx_mux);
}

static void recovery_rx_ready(uint8_t interface_number)
{
    if(interface_number != 0U) return;
    uint32_t binding = slashvibe_recovery_usb_generation();
    size_t remaining = bsp_usb_cdc_rx_available();
    if(remaining > RECOVERY_RX_BUDGET) remaining = RECOVERY_RX_BUDGET;
    bool overflow = false;
    uint8_t bytes[RECOVERY_RX_CHUNK];

    while(remaining > 0U && binding == slashvibe_recovery_usb_generation()) {
        size_t limit = remaining < sizeof(bytes) ? remaining : sizeof(bytes);
        size_t count = bsp_usb_cdc_rx_read(bytes, limit);
        if(count == 0U) break;
        remaining -= count;
        if(overflow) continue;  /* Discard the remaining bytes of this notification. The next notification can be retried immediately. */

        taskENTER_CRITICAL(&s_rx_mux);
        if(binding != slashvibe_recovery_usb_generation()) {
            taskEXIT_CRITICAL(&s_rx_mux);
            break;
        }
        if(count > sizeof(s_rx_bytes) - s_used) {
            binding = reset_rx_locked();
            overflow = true;
        } else {
            size_t tail = (s_head + s_used) % sizeof(s_rx_bytes);
            size_t first = sizeof(s_rx_bytes) - tail;
            if(first > count) first = count;
            memcpy(s_rx_bytes + tail, bytes, first);
            memcpy(s_rx_bytes, bytes + first, count - first);
            s_used += count;
        }
        taskEXIT_CRITICAL(&s_rx_mux);
    }
    if(overflow) ESP_LOGW(TAG, "Recovery RX overflow, reset session");
}

esp_err_t slashvibe_recovery_usb_start(void)
{
    ESP_RETURN_ON_ERROR(bsp_usb_device_prepare(), TAG, "CDC writer init failed");
    const bsp_usb_cdc_rx_callbacks_t callbacks = {
        .received = recovery_rx_ready,
        .reset = recovery_rx_reset,
    };
    ESP_RETURN_ON_ERROR(bsp_usb_cdc_rx_bind(&callbacks), TAG, "CDC reader binding failed");
    return bsp_usb_device_start(NULL, NULL);
}

void slashvibe_recovery_usb_poll(void)
{
    uint8_t bytes[RECOVERY_RX_CHUNK];
    size_t forwarded = 0U;
    while(forwarded < RECOVERY_RX_BUDGET) {
        taskENTER_CRITICAL(&s_rx_mux);
        const uint32_t binding = slashvibe_recovery_usb_generation();
        size_t count = RECOVERY_RX_BUDGET - forwarded;
        if(count > sizeof(bytes)) count = sizeof(bytes);
        if(count > s_used) count = s_used;
        size_t first = sizeof(s_rx_bytes) - s_head;
        if(first > count) first = count;
        memcpy(bytes, s_rx_bytes + s_head, first);
        memcpy(bytes + first, s_rx_bytes, count - first);
        s_head = (s_head + count) % sizeof(s_rx_bytes);
        s_used -= count;
        taskEXIT_CRITICAL(&s_rx_mux);

        if(s_protocol_generation != binding) {
            slashvibe_recovery_protocol_reset(binding);
            s_protocol_generation = binding;
        }
        if(count == 0U) break;
        slashvibe_recovery_protocol_consume(bytes, count, binding);
        forwarded += count;
    }
}
