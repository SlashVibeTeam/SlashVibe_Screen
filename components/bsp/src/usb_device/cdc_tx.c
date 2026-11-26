#include "bsp/usb_device.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "tusb.h"
#include "class/cdc/cdc_device.h"

static StaticSemaphore_t s_cdc_tx_mutex_storage;
static SemaphoreHandle_t s_cdc_tx_mutex;
static bsp_usb_device_status_cb_t s_status_cb;
static void *s_status_user_ctx;

esp_err_t bsp_usb_device_tx_init(bsp_usb_device_status_cb_t status_cb, void *context)
{
    if(status_cb == NULL) return ESP_ERR_INVALID_ARG;
    if(s_cdc_tx_mutex != NULL) {
        return s_status_cb == status_cb && s_status_user_ctx == context ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_cdc_tx_mutex = xSemaphoreCreateMutexStatic(&s_cdc_tx_mutex_storage);
    if(s_cdc_tx_mutex == NULL) return ESP_ERR_NO_MEM;
    s_status_cb = status_cb;
    s_status_user_ctx = context;
    return ESP_OK;
}

void bsp_usb_device_get_status(bsp_usb_device_status_t *status)
{
    if(status == NULL) {
        return;
    }
    memset(status, 0, sizeof(*status));
    if(s_status_cb != NULL) {
        s_status_cb(status, s_status_user_ctx);
    }
}


esp_err_t bsp_usb_cdc_tx_begin(uint32_t timeout_ms)
{
    if(timeout_ms == UINT32_MAX) return ESP_ERR_INVALID_ARG;
    bsp_usb_device_status_t status;
    bsp_usb_device_get_status(&status);
    if(!status.tinyusb_installed || !status.cdc_connected || !tud_ready()) {
        return ESP_ERR_INVALID_STATE;
    }
    if(s_cdc_tx_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    TickType_t ticks = timeout_ms == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xSemaphoreTake(s_cdc_tx_mutex, ticks) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

static esp_err_t bsp_usb_cdc_tx_fail(esp_err_t result)
{
    (void)tud_cdc_n_write_clear(0);
    return result;
}

esp_err_t bsp_usb_cdc_tx_try_frame(const void *data, size_t len)
{
    if(!data || len == 0 || len > CFG_TUD_CDC_TX_BUFSIZE) return ESP_ERR_INVALID_ARG;
    if(!tud_ready() || !tud_cdc_n_connected(0)) return ESP_ERR_INVALID_STATE;
    if(tud_cdc_n_write_available(0) != CFG_TUD_CDC_TX_BUFSIZE) return ESP_ERR_NOT_FINISHED;
    if(tud_cdc_n_write(0, data, len) != len) return bsp_usb_cdc_tx_fail(ESP_FAIL);
    (void)tud_cdc_n_write_flush(0);
    return ESP_OK;
}

static esp_err_t bsp_usb_cdc_tx_wait_queued(TickType_t start,
                                                    TickType_t timeout_ticks,
                                                    uint32_t timeout_ms,
                                                    uint32_t generation, uint32_t (*read_generation)(void))
{
    while(tud_cdc_n_write_available(0) < CFG_TUD_CDC_TX_BUFSIZE) {
        if(generation != read_generation()) return bsp_usb_cdc_tx_fail(ESP_ERR_INVALID_STATE);
        if(!tud_ready() || !tud_cdc_n_connected(0)) {
            return bsp_usb_cdc_tx_fail(ESP_ERR_INVALID_STATE);
        }
        (void)tud_cdc_n_write_flush(0);
        if(timeout_ms != UINT32_MAX &&
           xTaskGetTickCount() - start >= timeout_ticks) {
            return bsp_usb_cdc_tx_fail(ESP_ERR_TIMEOUT);
        }
        vTaskDelay(1);
    }
    return generation != read_generation() ?
        bsp_usb_cdc_tx_fail(ESP_ERR_INVALID_STATE) : ESP_OK;
}

esp_err_t bsp_usb_cdc_tx_write_bound(const void *data, size_t len, uint32_t timeout_ms,
                           uint32_t generation, uint32_t (*read_generation)(void))
{
    if(!read_generation || timeout_ms == UINT32_MAX) return ESP_ERR_INVALID_ARG;
    if(data == NULL || len == 0) {
        return data == NULL && len != 0 ? ESP_ERR_INVALID_ARG : ESP_OK;
    }

    if(generation != read_generation()) return ESP_ERR_INVALID_STATE;
    const uint8_t *bytes = (const uint8_t *)data;
    size_t offset = 0;
    TickType_t start = xTaskGetTickCount();
    TickType_t timeout_ticks = pdMS_TO_TICKS(timeout_ms);

    while(offset < len) {
        if(generation != read_generation())
            return offset ? bsp_usb_cdc_tx_fail(ESP_ERR_INVALID_STATE) : ESP_ERR_INVALID_STATE;
        if(!tud_ready() || !tud_cdc_n_connected(0)) {
            return bsp_usb_cdc_tx_fail(ESP_ERR_INVALID_STATE);
        }

        uint32_t available = tud_cdc_n_write_available(0);
        if(available == 0) {
            (void)tud_cdc_n_write_flush(0);
            if(timeout_ms != UINT32_MAX &&
               xTaskGetTickCount() - start >= timeout_ticks) {
                return bsp_usb_cdc_tx_fail(ESP_ERR_TIMEOUT);
            }
            vTaskDelay(1);
            continue;
        }

        size_t remaining = len - offset;
        uint32_t chunk = remaining < available ? (uint32_t)remaining : available;
        uint32_t written = tud_cdc_n_write(0, bytes + offset, chunk);
        if(written == 0) {
            (void)tud_cdc_n_write_flush(0);
            if(timeout_ms != UINT32_MAX &&
               xTaskGetTickCount() - start >= timeout_ticks) {
                return bsp_usb_cdc_tx_fail(ESP_ERR_TIMEOUT);
            }
            vTaskDelay(1);
            continue;
        }
        offset += written;
        if(generation != read_generation()) return bsp_usb_cdc_tx_fail(ESP_ERR_INVALID_STATE);
        (void)tud_cdc_n_write_flush(0);
    }

    return bsp_usb_cdc_tx_wait_queued(start, timeout_ticks, timeout_ms, generation, read_generation);
}

void bsp_usb_cdc_tx_end(void)
{
    if(s_cdc_tx_mutex != NULL) {
        xSemaphoreGive(s_cdc_tx_mutex);
    }
}
