#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* V6 JL receiver ports. The boot owner opens each port once and stops its
 * workers before close. Upper layers serialize UART records and own framing. */
esp_err_t bsp_mic_rx_uart_init(void);
esp_err_t bsp_mic_rx_uart_close(void);
int bsp_mic_rx_uart_read(uint8_t *bytes, size_t capacity, uint32_t timeout_ms);
int bsp_mic_rx_uart_write_fifo(const uint8_t *bytes, size_t length);
esp_err_t bsp_mic_rx_uart_drain(uint32_t timeout_ms);

/* Boot owner only. Reserve DMA without starting capture. init enables the
 * reserved channel once its reader can run. Both accept identical retries. */
esp_err_t bsp_mic_rx_i2s_prepare(uint32_t rate_hz, uint32_t dma_frames);
esp_err_t bsp_mic_rx_i2s_init(uint32_t rate_hz, uint32_t dma_frames);
esp_err_t bsp_mic_rx_i2s_read(int16_t *slots, size_t capacity_bytes, size_t *bytes_read, uint32_t timeout_ms);
esp_err_t bsp_mic_rx_i2s_close(void);
/* Nonblocking count of dropped DMA queue entries since boot. */
uint32_t bsp_mic_rx_i2s_queue_overflows(void);

#ifdef __cplusplus
}
#endif
