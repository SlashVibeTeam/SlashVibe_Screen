#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The caller owns the whole-record UART mutex. No ring buffer is required. */
typedef struct {
    uint32_t (*now_ms)(void *context);
    int (*write_fifo)(const uint8_t *bytes, size_t length, void *context);
    bool (*drain)(uint32_t timeout_ms, void *context);
    void *context;
} slashvibe_mic_uart_tx_io_t;

/* Monotonic millisecond deadlines less than half a clock cycle ahead. */
static inline uint32_t slashvibe_mic_uart_remaining_ms(uint32_t now, uint32_t deadline)
{
    const uint32_t remaining = deadline - now;
    return remaining <= INT32_MAX ? remaining : 0;
}

bool slashvibe_mic_uart_write_record_until(const slashvibe_mic_uart_tx_io_t *io,
                                           const uint8_t *wire, size_t length,
                                           uint32_t deadline_ms, bool *needs_delimiter);
bool slashvibe_mic_uart_write_record(const slashvibe_mic_uart_tx_io_t *io,
                                     const uint8_t *wire, size_t length,
                                     uint32_t timeout_ms, bool *needs_delimiter);
