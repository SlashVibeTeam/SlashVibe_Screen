#include "bsp/mic_rx.h"

#include "driver/uart.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "sdkconfig.h"

static const char *TAG = "jl_rx_uart";
static bool owned;

#define MIC_UART_RX_BUFFER_BYTES 2048
/* Each record uses the FIFO and the caller's absolute drain deadline. */
#define MIC_UART_TX_BUFFER_BYTES 0

esp_err_t bsp_mic_rx_uart_init(void)
{
    if(owned) return ESP_OK;
    if(uart_is_driver_installed(CONFIG_SLASHVIBE_AW_UART_NUM)) return ESP_ERR_INVALID_STATE;
    uart_config_t config = {
        .baud_rate = CONFIG_SLASHVIBE_AW_UART_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(uart_param_config(CONFIG_SLASHVIBE_AW_UART_NUM, &config),
                        TAG, "configure AW UART");
    ESP_RETURN_ON_ERROR(uart_set_pin(CONFIG_SLASHVIBE_AW_UART_NUM,
                                     CONFIG_SLASHVIBE_AW_UART_TX_GPIO,
                                     CONFIG_SLASHVIBE_AW_UART_RX_GPIO,
                                     UART_PIN_NO_CHANGE,
                                     UART_PIN_NO_CHANGE),
                        TAG, "configure AW UART pins");
    esp_err_t result = uart_driver_install(CONFIG_SLASHVIBE_AW_UART_NUM,
                               MIC_UART_RX_BUFFER_BYTES,
                               MIC_UART_TX_BUFFER_BYTES, 0, NULL, 0);
    if(result == ESP_OK) owned = true;
    return result;
}

esp_err_t bsp_mic_rx_uart_close(void)
{
    if(!owned) return ESP_OK;
    esp_err_t result = uart_driver_delete(CONFIG_SLASHVIBE_AW_UART_NUM);
    if(result == ESP_OK) owned = false;
    return result;
}

int bsp_mic_rx_uart_read(uint8_t *bytes, size_t capacity, uint32_t timeout_ms)
{
    if(!owned || !bytes) return -1;
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
    /* IDF repeats the timeout for each chunk. Only the first byte may wait. */
    if (!capacity) {
        return 0;
    }
    int first = uart_read_bytes(CONFIG_SLASHVIBE_AW_UART_NUM, bytes, 1, pdMS_TO_TICKS(timeout_ms));
    if (first <= 0 || capacity == 1) {
        return first;
    }
    int rest = uart_read_bytes(CONFIG_SLASHVIBE_AW_UART_NUM, bytes + 1, capacity - 1, 0);
    return rest < 0 ? rest : first + rest;
#else
    return uart_read_bytes(CONFIG_SLASHVIBE_AW_UART_NUM, bytes, capacity, pdMS_TO_TICKS(timeout_ms));
#endif
}

int bsp_mic_rx_uart_write_fifo(const uint8_t *bytes, size_t length)
{
    if(!owned || !bytes) return -1;
    return uart_tx_chars(CONFIG_SLASHVIBE_AW_UART_NUM, (const char *)bytes, length);
}

esp_err_t bsp_mic_rx_uart_drain(uint32_t timeout_ms)
{
    if(!owned) return ESP_ERR_INVALID_STATE;
    return uart_wait_tx_done(CONFIG_SLASHVIBE_AW_UART_NUM, pdMS_TO_TICKS(timeout_ms));
}
